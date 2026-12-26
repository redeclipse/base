// command.cpp: implements the parsing and execution of a tiny script language which
// is largely backwards compatible with the quake console language.

#define CPP_ENGINE_COMMAND 1
#define ENUM_DEFINE
#include "engine.h"

hashnameset<ident> idents(1<<16); // contains ALL vars/commands/aliases, sized so chains stay short
vector<ident *> identmap;
ident *dummyident = NULL;
int identflags = 0;

#ifdef CSPERF
csperfstate csperf;
#endif

#ifdef STANDALONE // macro workaround
bool consolerun = false;
int consolevars = 0;
#endif

VARN(0, numargs, _numargs, MAXARGS, 0, 0);

static inline void freearg(tagval &v)
{
    switch(v.type)
    {
        case VAL_STR: delete[] v.s; break;
        case VAL_CODE: if(v.code[-1] == CODE_START) delete[] (uchar *)&v.code[-1]; break;
    }
}

static inline void forcenull(tagval &v)
{
    switch(v.type)
    {
        case VAL_NULL: return;
    }
    freearg(v);
    v.setnull();
}

static inline float forcefloat(tagval &v)
{
    float f = 0.0f;
    switch(v.type)
    {
        case VAL_INT: f = v.i; break;
        case VAL_STR: case VAL_MACRO: case VAL_CSTR: f = parsefloat(v.s); break;
        case VAL_FLOAT: return v.f;
    }
    freearg(v);
    v.setfloat(f);
    return f;
}

static inline int forceint(tagval &v)
{
    int i = 0;
    switch(v.type)
    {
        case VAL_FLOAT: i = v.f; break;
        case VAL_STR: case VAL_MACRO: case VAL_CSTR: i = parseint(v.s); break;
        case VAL_INT: return v.i;
    }
    freearg(v);
    v.setint(i);
    return i;
}

static inline const char *forcestr(tagval &v)
{
    const char *s = "";
    switch(v.type)
    {
        case VAL_FLOAT: s = floatstr(v.f); break;
        case VAL_INT: s = intstr(v.i); break;
        case VAL_MACRO: case VAL_CSTR: s = v.s; break;
        case VAL_STR: return v.s;
    }
    freearg(v);
    v.setstr(newstring(s));
    return s;
}

static inline void forcearg(tagval &v, int type)
{
    switch(type)
    {
        case RET_STR: if(v.type != VAL_STR) forcestr(v); break;
        case RET_INT: if(v.type != VAL_INT) forceint(v); break;
        case RET_FLOAT: if(v.type != VAL_FLOAT) forcefloat(v); break;
    }
}

void tagval::cleanup()
{
    freearg(*this);
}

void tagval::reset()
{
    forcenull(*this);
}

static inline void freeargs(tagval *args, int &oldnum, int newnum)
{
    for(int i = newnum; i < oldnum; i++) freearg(args[i]);
    oldnum = newnum;
}

static inline void cleancode(ident &id)
{
    if(id.code)
    {
        CSPERFINC(aliasdiscard);
        id.code[0] -= 0x100;
        if(int(id.code[0]) < 0x100) delete[] id.code;
        id.code = NULL;
    }
}

static struct lockstr* lockedstrings = NULL;

struct lockstr
{
    const char *s;
    lockstr* next;
    bool deleted;

    lockstr(const char *s) : s(s), next(lockedstrings), deleted(false)
    {
        lockedstrings = this;
    }

    ~lockstr();
};

static inline void freeidentstr(const char *s)
{
    for(lockstr *cur = lockedstrings; cur; cur = cur->next) if(CSPERFINC(lockwalk), cur->s == s)
    {
        cur->deleted = true;
        return;
    }
    delete[] s;
}

inline lockstr::~lockstr()
{
    lockedstrings = next;
    if(deleted) freeidentstr(s);
}

void ident::forcenull()
{
    if(valtype==VAL_STR) freeidentstr(val.s);
    valtype = VAL_NULL;
}

void ident::reset()
{
    forcenull();
    cleancode(*this);
}

struct nullval : tagval
{
    nullval() { setnull(); }
} nullval;
tagval noret = nullval, *commandret = &noret;

void clearoverride(ident &i)
{
    switch(i.type)
    {
        case ID_ALIAS:
            if(i.valtype==VAL_STR)
            {
                if(!i.val.s[0]) break;
                freeidentstr(i.val.s);
            }
            cleancode(i);
            i.valtype = VAL_STR;
            i.val.s = newstring(""); // aliases have no default, def belongs to variables
            break;
        case ID_VAR:
            *i.storage.i = i.def.i;
            i.changed();
            break;
        case ID_FVAR:
            *i.storage.f = i.def.f;
            i.changed();
            break;
        case ID_SVAR:
            freeidentstr(*i.storage.s);
            *i.storage.s = newstring(i.def.s);
            i.changed();
            break;
    }
}

void clearoverrides()
{
    enumerate(idents, ident, i, clearoverride(i));
}

static bool initedidents = false;
static vector<ident> *identinits = NULL;

static inline ident *addident(const ident &id)
{
    if(!initedidents)
    {
        if(!identinits) identinits = new vector<ident>;
        identinits->add(id);
        return NULL;
    }
    // a second builtin of a name would be silently dropped, leaving whichever came first in static init order
    if(idents.access(id.name)) fatal("Ident %s registered twice", id.name);
    ident &def = idents.access(id.name, id);
    def.index = identmap.length();
    return identmap.add(&def);
}

static bool initidents()
{
    initedidents = true;
    loopi(MAXARGS)
    {
        defformatstring(argname, "arg%d", i+1);
        newident(argname, IDF_ARG);
    }
    dummyident = newident("//dummy", IDF_UNKNOWN);
    if(identinits)
    {
        loopv(*identinits) addident((*identinits)[i]);
        DELETEP(identinits);
    }
    return true;
}
UNUSED static bool forceinitidents = initidents();

// positions for the script trace: compiled code from a known file keeps a table of where each statement came from after
// its final CODE_EXIT, read only when an error is printed, so running code never looks at it
#define LINETABLE_MAGIC 0x4C494E45U // "LINE"
#define CODE_LINES RET_INT // marks a CODE_START whose code has a table

static vector<char *> scriptsources; // file names positions refer to, by index
static hashtable<const char *, int> scriptsourceids;

static int scriptsource(const char *name)
{
    int *found = scriptsourceids.access(name);
    if(found) return *found;
    char *s = newstring(name);
    scriptsourceids[s] = scriptsources.length();
    scriptsources.add(s);
    return scriptsources.length()-1;
}

// the text being compiled when it came from a known place: lines are counted from its start
static struct compilesource
{
    const char *str, *end, *cur;
    int src, line, curline;
} *compilesrc = NULL;

static int sourceline(const char *p)
{
    compilesource &cs = *compilesrc;
    if(p < cs.cur) { cs.cur = cs.str; cs.curline = cs.line; }
    while(cs.cur < p)
    {
        const char *nl = (const char *)memchr(cs.cur, '\n', p - cs.cur);
        if(!nl) { cs.cur = p; break; }
        cs.curline++;
        cs.cur = nl + 1;
    }
    return cs.curline;
}

static inline bool insource(const char *p) { return compilesrc && p >= compilesrc->str && p <= compilesrc->end; }

struct linerec { uint start, end, line; };
static vector<linerec> linerecs; // collected while compiling, appended to the code at the end

static inline void addlinerec(int start, int end, int line)
{
    linerec &r = linerecs.add();
    r.start = start;
    r.end = end;
    r.line = line;
}

// the code running at each level of runcode, and the last command or assignment it reached
struct runframe
{
    const uint *entry, *pc;
    runframe *prev;
};
static runframe *curframe = NULL;

// the start of the compiled code a frame runs, found from how it was entered
static const uint *framechunk(const runframe *f)
{
    for(; f; f = f->prev)
    {
        const uint *e = f->entry;
        if((*e&CODE_OP_MASK) == CODE_START) return e;
        switch(e[-1]&CODE_OP_MASK)
        {
            case CODE_START: return e-1;
            case CODE_OFFSET: return e - int(e[-1]>>8);
        }
        // entered from inside its own code (CODE_ENTER, CODE_LOCAL and the like), so it is in its caller's
    }
    return NULL;
}

static const uint *skipcode(const uint *code, tagval &result);

static const uint *linetable(const uint *chunk)
{
    if(!chunk || (chunk[0]&0xFF) != (CODE_START|CODE_LINES)) return NULL;
    const uint *table = skipcode(chunk+1, noret);
    return table[0] == LINETABLE_MAGIC ? table : NULL;
}

// the innermost statement or block holding an offset into the code: records are sorted by start, outer ones first;
// hint, when given, is where the last search ended, as a file loading defines things in order
static int findline(const uint *table, uint offset, int *hint = NULL)
{
    const linerec *recs = (const linerec *)&table[3];
    int num = int(table[2]), lo = 0, hi = num; // before lo starts at or before offset, from hi on starts after it
    if(hint && *hint >= 0 && *hint < num && recs[*hint].start <= offset)
    {   // a few records on from the last search, before halving what is left
        lo = *hint + 1;
        for(int steps = 0; steps < 8 && lo < num && recs[lo].start <= offset; steps++) lo++;
        if(lo >= num || recs[lo].start > offset) hi = lo;
    }
    while(lo < hi)
    {
        int mid = (lo + hi)/2;
        if(recs[mid].start <= offset) lo = mid + 1;
        else hi = mid;
    }
    if(hint) *hint = lo - 1;
    for(int i = lo-1; i >= 0; i--) if(recs[i].end > offset) return recs[i].line;
    return 0;
}

// the nearest position known for the code running now, walking out to whoever called it
static bool runposition(int &src, int &line)
{
    for(const runframe *f = curframe; f; f = f->prev)
    {
        const uint *chunk = framechunk(f), *table = linetable(chunk);
        if(!table) continue;
        line = findline(table, uint(f->pc - 1 - chunk));
        if(!line) continue;
        src = int(table[1]);
        return true;
    }
    return false;
}

// the file being loaded, whose definitions remember where they were made
static struct loadsource
{
    const uint *chunk, *table;
    int hint; // where the last definition's search ended
} *curload = NULL;

static bool loaddefinition(const char *str, int &src, int &line)
{
    if(!curload->table || framechunk(curframe) != curload->chunk) return false;
    const uint *chunk = curload->chunk, *table = curload->table;
    uint offset;
    // a block the file gave as a string argument is still inside its compiled code, so it is found exactly
    const uchar *bytes = (const uchar *)str, *base = (const uchar *)chunk;
    if(bytes && bytes > base && bytes < (const uchar *)table) offset = uint((bytes - base)/sizeof(uint)) - 1;
    else offset = uint(curframe->pc - 1 - chunk);
    line = findline(table, offset, &curload->hint);
    if(!line) return false;
    src = int(table[1]);
    return true;
}

static inline bool definedat(const char *str, int &src, int &line) { return curload && loaddefinition(str, src, line); }

static struct identlink
{
    ident *id;
    identlink *next;
    int usedargs;
    identstack *argstack;
} noalias = { NULL, NULL, (1<<MAXARGS)-1, NULL }, *aliasstack = &noalias;

VAR(0, dbgalias, 0, 20, 1000);

static void debugalias()
{
    if(!dbgalias) return;
    int total = 0, depth = 0;
    for(identlink *l = aliasstack; l != &noalias; l = l->next) total++;
    for(identlink *l = aliasstack; l != &noalias; l = l->next)
    {
        ident *id = l->id;
        ++depth;
        if(depth < dbgalias) conoutf(colourred, "  %d) %s", total-depth+1, id->name);
        else if(l->next == &noalias) conoutf(colourred, depth == dbgalias ? "  %d) %s" : "  ..%d) %s", total-depth+1, id->name);
    }
}

const scriptorigin *curscriptorigin = NULL;

VAR(IDF_PERSIST, dbgscript, 0, 1, 2); // the script trace after an error: 0 off, 1 on one line, 2 with the aliases on their own lines

static void describeorigin(bigstring &buf, const scriptorigin *o)
{
    switch(o->type)
    {
        case SCRIPT_FILE: concformatstring(buf, "loading %s", o->name); break;
        case SCRIPT_UI: concformatstring(buf, "%s%s%s", o->name ? o->name : "ui", o->action ? " " : "", o->action ? o->action : ""); break;
        case SCRIPT_BIND: concformatstring(buf, "bind %s", o->name); break;
        case SCRIPT_TIMER:
            concatstring(buf, "timer");
            if(o->from) { concatstring(buf, ", from "); describeorigin(buf, o->from); }
            break;
        case SCRIPT_CONSOLE: concatstring(buf, "console"); break;
        case SCRIPT_EVENT: concformatstring(buf, "event %s", o->name); break;
        case SCRIPT_MAP: concformatstring(buf, "map %s", o->name); break;
        case SCRIPT_WEB: concformatstring(buf, "web %s%s%s", o->action, o->name ? " " : "", o->name ? o->name : ""); break;
        case SCRIPT_REMOTE: concformatstring(buf, "server command %s%s%s", o->name, o->action ? " from " : "", o->action ? o->action : ""); break;
        case SCRIPT_STARTUP: concatstring(buf, "command line"); break;
    }
}

// pos: where the error is when that is known already, as it is for parse errors
static void buildtrace(bigstring &buf, int possrc = -1, int posline = 0)
{
    buf[0] = '\0';
    bigstring origin = "", chain = "", pos = "";
    if(curscriptorigin) describeorigin(origin, curscriptorigin);
    int src = possrc, line = posline;
    if((line > 0 || runposition(src, line)) && scriptsources.inrange(src)) formatstring(pos, "%s:%d", scriptsources[src], line);
    else for(identlink *l = aliasstack; l != &noalias; l = l->next) if(l->id->defline > 0 && !l->id->stack && scriptsources.inrange(l->id->defsrc))
    { // without dbgscriptlines, the innermost alias a file defined says where
        formatstring(pos, "defined at %s:%d", scriptsources[l->id->defsrc], l->id->defline);
        src = -1;
        break;
    }
    if(dbgscript == 1 && dbgalias)
    {
        // innermost first in the list, printed outermost first; past dbgalias keep the outermost and the innermost ones
        static vector<ident *> links;
        links.setsize(0);
        for(identlink *l = aliasstack; l != &noalias; l = l->next) links.add(l->id);
        int total = links.length();
        loopvrev(links)
        {
            if(total > dbgalias && i != total-1 && i > dbgalias-2)
            {
                if(i == total-2) concatstring(chain, " > ..");
                continue;
            }
            if(chain[0]) concatstring(chain, " > ");
            concatstring(chain, links[i]->name);
        }
    }
    if(chain[0])
    {
        concatstring(buf, "  in ");
        if(origin[0]) concformatstring(buf, "%s > ", origin);
        concatstring(buf, chain);
        if(pos[0]) concformatstring(buf, " (%s)", pos);
    }
    else if(pos[0] && src < 0)
    {
        concformatstring(buf, "  %s%s", origin[0] ? "in " : "", origin);
        concformatstring(buf, origin[0] ? " (%s)" : "%s", pos);
    }
    else if(pos[0])
    {
        concformatstring(buf, "  at %s", pos);
        // loading the file the position is in says nothing more
        bool samefile = curscriptorigin && curscriptorigin->type == SCRIPT_FILE && curscriptorigin->name && !strcmp(curscriptorigin->name, scriptsources[src]);
        if(origin[0] && !samefile) concformatstring(buf, " (%s)", origin);
    }
    else if(origin[0]) concformatstring(buf, "  in %s", origin);
}

static int rundepth = 0;

// a script error and its trace are printed once while they keep repeating, watching several at once so errors that take
// turns are caught too; a second after it was printed, an error's count follows and it is forgotten, to print in full again
#define SCRIPTREPEATMILLIS 1000
#define SCRIPTREPEATS 16
struct scriptrepeat
{
    char *key; // the error, a newline and its trace
    uint hash;
    int msglen, repeats, millis;
};
static struct scripterrors
{
    vector<scriptrepeat> recent;
    bigstring lasttrace;
    bool printing;
} scripterrs;

static void flushrepeat(int i)
{
    scriptrepeat &r = scripterrs.recent[i];
    if(r.repeats)
    {
        conoutf(colourgrey, "%.*s (repeated %d %s)", r.msglen, r.key, r.repeats, r.repeats != 1 ? "times" : "time");
        scripterrs.lasttrace[0] = '\0'; // what comes next is printed in full again
    }
    delete[] r.key;
    scripterrs.recent.remove(i);
}

void flushscripterrors()
{
    loopv(scripterrs.recent) if(totalmillis - scripterrs.recent[i].millis >= SCRIPTREPEATMILLIS) flushrepeat(i--);
}

static int nodebug = 0;

// a command printing several errors in a row gets its trace once: same: leave out a trace the last error already had
static void scripterror(const char *msg, bool same = false, int colour = -1, int possrc = -1, int posline = 0)
{
    if(colour < 0) colour = colourred;
    bigstring tracebuf = "";
    if(dbgscript) buildtrace(tracebuf, possrc, posline);
    bigstring key; // repeats are matched by the whole trace, before it is left out as the same as the last one
    formatstring(key, "%s\n%s", msg, tracebuf);
    uint hash = hthash(key);
    loopv(scripterrs.recent) if(scripterrs.recent[i].hash == hash && !strcmp(scripterrs.recent[i].key, key))
    {
        scripterrs.recent[i].repeats++;
        return;
    }
    bool trace = !same || strcmp(tracebuf, scripterrs.lasttrace);
    if(!trace) tracebuf[0] = '\0';
    scripterrs.printing = true;
    if(scripterrs.recent.length() >= SCRIPTREPEATS) flushrepeat(0);
    scriptrepeat &r = scripterrs.recent.add();
    r.key = newstring(key);
    r.hash = hash;
    r.msglen = int(strlen(msg));
    r.repeats = 0;
    r.millis = totalmillis;
    conoutf(colour, "%s", msg);
    if(tracebuf[0]) conoutf(colour, "%s", tracebuf);
    if(trace && dbgscript >= 2) debugalias();
    if(trace) copystring(scripterrs.lasttrace, tracebuf);
    scripterrs.printing = false;
}


static void debugcode(const char *fmt, ...) PRINTFARGS(1, 2);

static void debugcode(const char *fmt, ...)
{
    if(nodebug) return;

    defvformatbigstring(msg, fmt, fmt);
    scripterror(msg);
}

static void debugcodeline(const char *p, const char *fmt, ...) PRINTFARGS(2, 3);

static void debugcodeline(const char *p, const char *fmt, ...)
{
    if(nodebug) return;

    defvformatbigstring(msg, fmt, fmt);
    // the trace names the file and line, as it does for every other error
    int src = -1, line = 0;
    if(insource(p) && compilesrc->src >= 0) { src = compilesrc->src; line = sourceline(p); }
    scripterror(msg, false, -1, src, line);
}

ICOMMAND(IDF_SAFE, nodebug, "e", (uint *body), { nodebug++; executeret(body, *commandret); nodebug--; });

void addident(ident *id)
{
    addident(*id);
}

static inline void pusharg(ident &id, const tagval &v, identstack &stack)
{
    stack.val = id.val;
    stack.valtype = id.valtype;
    stack.next = id.stack;
    id.stack = &stack;
    id.setval(v);
    cleancode(id);
}

static inline void poparg(ident &id)
{
    if(!id.stack) return;
    identstack *stack = id.stack;
    if(id.valtype == VAL_STR) freeidentstr(id.val.s);
    id.setval(*stack);
    cleancode(id);
    id.stack = stack->next;
}

static inline void undoarg(ident &id, identstack &stack)
{
    identstack *prev = id.stack;
    stack.val = id.val;
    stack.valtype = id.valtype;
    stack.next = prev;
    id.stack = prev->next;
    id.setval(*prev);
    cleancode(id);
}

#define UNDOFLAG (1<<MAXARGS)
#define UNDOARGS \
    identstack argstack[MAXARGS]; \
    identlink *prevstack = aliasstack; \
    identlink aliaslink; \
    for(int undos = 0; prevstack != &noalias; prevstack = prevstack->next) \
    { \
        if(prevstack->usedargs & UNDOFLAG) ++undos; \
        else if(undos > 0) --undos; \
        else \
        { \
            prevstack = prevstack->next; \
            for(int argmask = aliasstack->usedargs & ~UNDOFLAG, i = 0; argmask; argmask >>= 1, i++) if(argmask&1) \
                undoarg(*identmap[i], argstack[i]); \
            aliaslink.id = aliasstack->id; \
            aliaslink.next = aliasstack; \
            aliaslink.usedargs = UNDOFLAG | prevstack->usedargs; \
            aliaslink.argstack = prevstack->argstack; \
            aliasstack = &aliaslink; \
            break; \
        } \
    } \

static inline void redoarg(ident &id, const identstack &stack)
{
    identstack *prev = stack.next;
    prev->val = id.val;
    prev->valtype = id.valtype;
    id.stack = prev;
    id.setval(stack);
    cleancode(id);
}

#define REDOARGS \
    if(aliasstack == &aliaslink) \
    { \
        prevstack->usedargs |= aliaslink.usedargs & ~UNDOFLAG; \
        aliasstack = aliaslink.next; \
        for(int argmask = aliasstack->usedargs & ~UNDOFLAG, i = 0; argmask; argmask >>= 1, i++) if(argmask&1) \
            redoarg(*identmap[i], argstack[i]); \
    }

ICOMMAND(IDF_SAFE, push, "rTe", (ident *id, tagval *v, uint *code),
{
    if(id->type != ID_ALIAS || id->index < MAXARGS) return;
    identstack stack;
    pusharg(*id, *v, stack);
    v->type = VAL_NULL;
    id->flags &= ~IDF_UNKNOWN;
    executeret(code, *commandret);
    poparg(*id);
});

static inline void pushalias(ident &id, identstack &stack)
{
    if(id.type == ID_ALIAS && id.index >= MAXARGS)
    {
        pusharg(id, nullval, stack);
        id.flags &= ~IDF_UNKNOWN;
    }
}

static inline void popalias(ident &id)
{
    if(id.type == ID_ALIAS && id.index >= MAXARGS) poparg(id);
}

KEYWORD(IDF_SAFE, local, ID_LOCAL);

static inline bool checknumber(const char *s)
{
    if(isdigit(s[0])) return true;
    else switch(s[0])
    {
        case '+': case '-': return isdigit(s[1]) || (s[1] == '.' && isdigit(s[2]));
        case '.': return isdigit(s[1]) != 0;
        default: return false;
    }
}
static inline bool checknumber(const stringslice &s) { return checknumber(s.str); }

template<class T> static inline ident *newident(const T &name, int flags, int level = 0)
{
    ident *id = idents.access(name);
    if(!id)
    {
        if(checknumber(name))
        {
            debugcode("Number %.*s is not a valid identifier name", stringlen(name), stringptr(name));
            return dummyident;
        }
        id = addident(ident(ID_ALIAS, newstring(name), flags, level));
    }
    return id;
}

static inline ident *forceident(tagval &v)
{
    switch(v.type)
    {
        case VAL_IDENT: case VAL_LOCAL: return v.id;
        case VAL_MACRO: case VAL_CSTR:
        {
            ident *id = newident(v.s, IDF_UNKNOWN);
            v.setident(id);
            return id;
        }
        case VAL_STR:
        {
            ident *id = newident(v.s, IDF_UNKNOWN);
            delete[] v.s;
            v.setident(id);
            return id;
        }
    }
    freearg(v);
    v.setident(dummyident);
    return dummyident;
}

ident *newident(const char *name, int flags, int level)
{
    return newident<const char *>(name, flags, level);
}

ident *writeident(const char *name, int flags, int level)
{
    ident *id = newident(name, flags, level);
    if(id->index < MAXARGS && !(aliasstack->usedargs&(1<<id->index)))
    {
        pusharg(*id, nullval, aliasstack->argstack[id->index]);
        aliasstack->usedargs |= 1<<id->index;
    }
    return id;
}

ident *readident(const char *name)
{
    ident *id = idents.access(name);
    if(id && id->index < MAXARGS && !(aliasstack->usedargs&(1<<id->index)))
       return NULL;
    return id;
}

void printreadonly(ident *id)
{
    debugcode("Variable %s is read-only (%d [%d])", id->name, id->type, id->flags);
}

void printeditonly(ident *id)
{
    debugcode("Variable %s is only directly modifiable in editmode (%d [%d])", id->name, id->type, id->flags);
}

void resetvar(char *name)
{
    ident *id = idents.access(name);
    if(!id) return;
    if(id->flags&IDF_READONLY) printreadonly(id);
    else if(id->flags&IDF_MAP || id->flags&IDF_CLIENT || id->flags&IDF_SERVER)
        debugcode("Variable %s cannot be reset (%d [%d])", id->name, id->type, id->flags);
    else
    {
        clearoverride(*id);
        if(consolevars >= (consolerun ? 1 : 2)) printvar(id);
    }
}

COMMAND(0, resetvar, "s");

static inline void setarg(ident &id, tagval &v)
{
    if(aliasstack->usedargs&(1<<id.index))
    {
        if(id.valtype == VAL_STR) freeidentstr(id.val.s);
        id.setval(v);
        cleancode(id);
    }
    else
    {
        pusharg(id, v, aliasstack->argstack[id.index]);
        aliasstack->usedargs |= 1<<id.index;
    }
}

static inline void setalias(ident &id, tagval &v, bool mapdef, bool quiet = false)
{
    // a local is whatever a local statement is hiding now, as well as a name first seen in one (IDF_LOCAL)
    bool local = id.stack || id.flags&IDF_LOCAL;
    if(mapdef && !local && !(id.flags&IDF_MAP) && !(id.flags&IDF_UNKNOWN))
    {
        debugcode("Cannot redefine %s as a map alias (%d [%d])", id.name, id.type, id.flags);
        return;
    }
#ifndef STANDALONE
    if(!quiet && !local && !(identflags&IDF_MAP) && !editmode && (mapdef || (id.flags&IDF_MAP && !(id.flags&IDF_REWRITE))))
    {
        printeditonly(&id);
        return;
    }
#endif
    // a local's value has no definition of its own: the one kept is the hidden alias's, for when the local is popped
    if(!id.stack && !definedat(v.type == VAL_MACRO || v.type == VAL_CSTR ? v.s : NULL, id.defsrc, id.defline)) { id.defsrc = -1; id.defline = 0; }
    if(id.valtype == VAL_STR) freeidentstr(id.val.s);
    id.setval(v);
    cleancode(id);
    if(id.stack) return; // the flags are the hidden alias's, so Map script setting a local doesn't make it a map alias

    int oldflags = id.flags;
    id.flags = 0;

    if(oldflags&IDF_LOCAL) id.flags |= IDF_LOCAL; // must preserve local flag
    else
    {
        if(quiet) id.flags |= oldflags&IDF_META; // do not add the quiet flag if it was absent before
        if(mapdef || oldflags&IDF_MAP) id.flags |= IDF_MAP;
        id.flags |= oldflags&IDF_PERSIST;
#ifndef STANDALONE
        // map meta is this player's own, such as the editor's version, and never sent, even to an alias the map made plain
        if(!quiet) client::editvar(&id, !(identflags&IDF_MAP));
#endif
        if(consolevars >= (consolerun ? 1 : 2)) printvar(&id);
    }
}

static void setalias(const char *name, tagval &v, bool mapdef, bool quiet = false)
{
    ident *id = idents.access(name);
    if(id)
    {
        switch(id->type)
        {
            case ID_ALIAS:
                if(id->index < MAXARGS) setarg(*id, v);
                else setalias(*id, v, mapdef, quiet);
                return;
            case ID_VAR:
                setvarchecked(id, v.getint());
                break;
            case ID_FVAR:
                setfvarchecked(id, v.getfloat());
                break;
            case ID_SVAR:
                setsvarchecked(id, v.getstr());
                break;
            case ID_COMMAND:
                if(id->flags&IDF_EMUVAR)
                {
                    execute(id, &v, 1);
                    if(consolevars >= (consolerun ? 1 : 2)) printvar(id);
                    break;
                }
                // fall through
            default:
                debugcode("Cannot redefine builtin %s with an alias (%d [%d])", id->name, id->type, id->flags);
                break;
        }
        freearg(v);
    }
    else if(checknumber(name))
    {
        debugcode("Cannot alias number %s", name);
        freearg(v);
    }
    else
    {
#ifndef STANDALONE
        if(!(identflags&IDF_MAP) && !editmode && mapdef && !quiet)
        {
            debugcode("Cannot create %s as a map alias outside editmode", name);
            return;
        }
#endif
        int extraflags = 0;
        if(mapdef) extraflags |= IDF_MAP;
        if(quiet) extraflags |= IDF_META;

        int src = -1, line = 0;
        if(!definedat(v.type == VAL_MACRO || v.type == VAL_CSTR ? v.s : NULL, src, line)) { src = -1; line = 0; }
        id = addident(ident(ID_ALIAS, newstring(name), v, identflags|extraflags, 0));
        id->defsrc = src;
        id->defline = line;
#ifndef STANDALONE
        client::editvar(id, !(identflags&IDF_MAP));
#endif
    }
}

void alias(const char *name, const char *action, bool mapdef, bool quiet)
{
    tagval v;
    v.setstr(newstring(action));
    setalias(name, v, mapdef, quiet);
}

void alias(const char *name, tagval &v, bool mapdef, bool quiet)
{
    setalias(name, v, mapdef, quiet);
}

ICOMMAND(IDF_SAFE, alias, "sT", (const char *name, tagval *v),
{
    setalias(name, *v, (identflags&IDF_MAP)!=0);
    v->type = VAL_NULL;
});

void mapalias(const char *name, const char *action)
{
    alias(name, action, true);
}
COMMAND(IDF_SAFE, mapalias, "ss");
ICOMMAND(IDF_SAFE, worldalias, "ss", (char *name, char *action), mapalias(name, action)); // backwards-comaptibility

void mapmeta(const char *name, const char *action)
{
    alias(name, action, true, true);
}
COMMAND(IDF_SAFE, mapmeta, "ss");
ICOMMAND(IDF_SAFE, worldmeta, "ss", (char *name, char *action), mapmeta(name, action)); // backwards-comaptibility

void remmapmeta(const char *name)
{
    if(identflags&IDF_MAP) return; // Map script may not make its own alias the user's, as that would run it outside the Sandbox
    ident *id = idents.access(name);
    if(id && (id->flags & (IDF_META | IDF_MAP)) == (IDF_META | IDF_MAP))
        id->flags &= ~(IDF_META | IDF_MAP);
}
COMMAND(IDF_SAFE, remmapmeta, "s");

void loadalias(const char *name, const char *fname, int *mapdef)
{
    string s;
    copystring(s, fname);
    char *buf = loadfile(s, NULL);
    if(!buf)
    {
        conoutf(colourred, "Could not read %s", fname);
        return;
    }
    tagval v;
    v.setstr(buf);
    setalias(name, v, *mapdef!=0);
}
COMMAND(0, loadalias, "ssi");

// variables and commands are registered through globals, see cube.h

int variable(const char *name, int min, int cur, int max, int *storage, identfun fun, int flags, int level)
{
    addident(ident(ID_VAR, name, min, cur, max, storage, fun, flags, level));
    return cur;
}

float fvariable(const char *name, float min, float cur, float max, float *storage, identfun fun, int flags, int level)
{
    addident(ident(ID_FVAR, name, min, cur, max, storage, fun, flags, level));
    return cur;
}

char *svariable(const char *name, const char *cur, char **storage, identfun fun, int flags, int level)
{
    addident(ident(ID_SVAR, name, newstring(cur), storage, fun, flags, level));
    return newstring(cur);
}

#define GETVAR(id, vartype, name, retval) \
    ident *id = idents.access(name); \
    if(!id || id->type!=vartype) \
    { \
        conoutf(colourred, "Cannot set %s: %s %s variable", name, id ? "not" : "no such", vartype == ID_VAR ? "integer" : (vartype == ID_FVAR ? "float" : "string")); \
        return retval; \
    }

int clampvar(ident *id, int val, int minval, int maxval, bool msg)
{
    int oldval = val;
    if(id->flags&IDF_HEX && uint(maxval) == 0xFFFFFFFFU)
    {
        if(uint(val) < uint(minval)) val = uint(minval);
        else if(uint(val) > uint(maxval)) val = uint(maxval);
        if(msg && val != oldval) debugcode("Valid range for %s is 0x%X..0x%X", id->name, uint(minval), uint(maxval));
        return val;
    }
    else if(val < minval) val = minval;
    else if(val > maxval) val = maxval;
    if(msg && val != oldval) debugcode(id->flags&IDF_HEX ?
            (minval <= 255 ? "Valid range for %s is %d..0x%X" : "Valid range for %s is 0x%X..0x%X") : "Valid range for %s is %d..%d",
                id->name, minval, maxval);
    return val;
}

float clampfvar(ident *id, float val, float minval, float maxval, bool msg)
{
    float oldval = val;
    if(val < minval) val = minval;
    else if(val > maxval) val = maxval;
    if(msg && val != oldval) debugcode("Valid range for %s is %s..%s", id->name, floatstr(minval), floatstr(maxval));
    return val;
}

struct defvar : identval
{
    char *name;
    uint *onchange;

    defvar() : name(NULL), onchange(NULL) {}

    ~defvar()
    {
        DELETEA(name);
        if(onchange) freecode(onchange);
    }

    static void changed(ident *id)
    {
        defvar *v = (defvar *)id->storage.p;
        if(v->onchange) execute(v->onchange);
    }
};

hashnameset<defvar> defvars;

#define DEFVAR(cmdname, fmt, args, typebody, body) \
    ICOMMAND(0, cmdname, fmt, args, \
    { \
        ident *id = idents.access(name); \
        if(id) \
        { \
            if(!defvars.access(name)) debugcode("Cannot redefine %s as a variable", name); \
            else { typebody; } \
            return; \
        } \
        name = newstring(name); \
        defvar &def = defvars[name]; \
        def.name = name; \
        body; \
        def.onchange = onchange[0] ? compilecode(onchange) : NULL; \
    });

#define DEFIVAR(cmdname, flags) \
    DEFVAR(cmdname, "siiis", (char *name, int *min, int *cur, int *max, char *onchange), \
        { \
            id->minval = *min; \
            id->maxval = *max; \
            *id->storage.i = clampvar(id, *id->storage.i, id->minval, id->maxval); \
            id->def.i = id->bin.i = clampvar(id, *cur, id->minval, id->maxval); \
        }, \
        def.i = variable(name, *min, *cur, *max, &def.i, defvar::changed, flags))

#define DEFFVAR(cmdname, flags) \
    DEFVAR(cmdname, "sfffs", (char *name, float *min, float *cur, float *max, char *onchange), \
        { \
            id->minvalf = *min; \
            id->maxvalf = *max; \
            *id->storage.f = clampfvar(id, *id->storage.f, id->minvalf, id->maxvalf); \
            id->def.f = id->bin.f = clampfvar(id, *cur, id->minvalf, id->maxvalf); \
        }, \
        def.f = fvariable(name, *min, *cur, *max, &def.f, defvar::changed, flags))

#define DEFSVAR(cmdname, flags) \
    DEFVAR(cmdname, "sss", (char *name, char *cur, char *onchange), , \
        def.s = svariable(name, cur, &def.s, defvar::changed, flags))


DEFIVAR(defvar, IDF_COMPLETE);
DEFIVAR(defvarp, IDF_COMPLETE|IDF_PERSIST);
DEFIVAR(defhvar, IDF_COMPLETE|IDF_HEX);
DEFIVAR(defhvarp, IDF_COMPLETE|IDF_PERSIST|IDF_HEX);
DEFFVAR(deffvar, IDF_COMPLETE);
DEFFVAR(deffvarp, IDF_COMPLETE|IDF_PERSIST);
DEFSVAR(defsvar, IDF_COMPLETE);
DEFSVAR(defsvarp, IDF_COMPLETE|IDF_PERSIST);

#ifdef STANDALONE
#define DEFTVAR(cmdname, flags) \
    DEFVAR(cmdname, "ssbs", (char *name, char *cur, int *tclamp, char *onchange), , \
        def.s = svariable(name, cur, &def.s, defvar::changed, flags))
#else
#define DEFTVAR(cmdname, flags) \
    DEFVAR(cmdname, "ssbs", (char *name, char *cur, int *tclamp, char *onchange), if(initing == NOT_INITING && *id->storage.s[0]) textureload(*id->storage.s, *tclamp >= 0 ? *tclamp : 3, true), \
        def.s = svariable(name, cur, &def.s, defvar::changed, flags); \
        if(initing == NOT_INITING && def.s[0]) textureload(def.s, *tclamp >= 0 ? *tclamp : 3, true))
#endif
DEFTVAR(deftvar, IDF_COMPLETE|IDF_TEXTURE|IDF_PRELOAD);
DEFTVAR(deftvarp, IDF_COMPLETE|IDF_TEXTURE|IDF_PERSIST|IDF_PRELOAD);

void setvar(const char *name, int i, bool dofunc, bool def, bool force)
{
    GETVAR(id, ID_VAR, name, );
    if(force) *id->storage.i = i;
    else *id->storage.i = clampvar(id, i, id->minval, id->maxval, false);
    if(def || versioning)
    {
        id->def.i = *id->storage.i;
        if(versioning == 2) id->bin.i = *id->storage.i;
    }
    if(dofunc) id->changed();
#ifndef STANDALONE
    if(versioning && id->flags&IDF_SERVER) setvar(&id->name[3], i, dofunc, def);
#endif
}

void setfvar(const char *name, float f, bool dofunc, bool def, bool force)
{
    GETVAR(id, ID_FVAR, name, );
    if(force) *id->storage.f = f;
    else *id->storage.f = clampfvar(id, f, id->minvalf, id->maxvalf, false);
    if(def || versioning)
    {
        id->def.f = *id->storage.f;
        if(versioning == 2) id->bin.f = *id->storage.f;
    }
    if(dofunc) id->changed();
#ifndef STANDALONE
    if(versioning && id->flags&IDF_SERVER) setfvar(&id->name[3], f, dofunc, def);
#endif
}

void setsvar(const char *name, const char *str, bool dofunc, bool def)
{
    GETVAR(id, ID_SVAR, name, );
    freeidentstr(*id->storage.s);
    *id->storage.s = newstring(str);
    if(def || versioning)
    {
        freeidentstr(id->def.s);
        id->def.s = newstring(*id->storage.s);
        if(versioning == 2)
        {
            freeidentstr(id->bin.s);
            id->bin.s = newstring(*id->storage.s);
        }
    }
    if(dofunc) id->changed();
#ifndef STANDALONE
    if(versioning && id->flags&IDF_SERVER) setsvar(&id->name[3], str, dofunc, def);
#endif
}

void setvarflag(const char *s, const char *v, int flag, const char *msg, bool alias)
{
    ident *id = idents.access(s);
    if(!id || (alias && id->type != ID_ALIAS))
    {
        if(verbose) conoutf(colourred, "Adding %s of %s failed as it is not available", msg, s);
        return;
    }
    bool on = false;
    if(isnumeric(*v)) on = atoi(v) != 0;
    else if(!strcasecmp("false", v)) on = false;
    else if(!strcasecmp("true", v)) on = true;
    else if(!strcasecmp("on", v)) on = true;
    else if(!strcasecmp("off", v)) on = false;
    if(on && !(id->flags&flag)) id->flags |= flag;
    else if(!on && id->flags&flag) id->flags &= ~flag;
}

ICOMMAND(0, setcomplete, "ss", (char *s, char *t), setvarflag(s, t, IDF_COMPLETE, "complete", false));
ICOMMAND(0, setpersist, "ss", (char *s, char *t), setvarflag(s, t, IDF_PERSIST, "persist", true));

// the order descriptions are set in, and the sections of the variables pages they go under:
// a level 0 section is a page, and a level 1 section a heading on the page it was first named under
struct descstate
{
    vector<char *> sections, abouts;
    vector<int> levels, parents, order, ordersections;
    int cursection, curpage;

    descstate() : cursection(-1), curpage(-1) {}
} descs;

void descsection(const char *name, int level, const char *about)
{
    loopv(descs.sections) if(!strcmp(descs.sections[i], name))
    {
        descs.cursection = i;
        if(!descs.levels[i]) descs.curpage = i;
        if(about && *about && !*descs.abouts[i]) { delete[] descs.abouts[i]; descs.abouts[i] = newstring(about); }
        return;
    }
    level = descs.curpage >= 0 ? clamp(level, 0, 1) : 0;
    descs.sections.add(newstring(name));
    descs.abouts.add(newstring(about ? about : ""));
    descs.levels.add(level);
    descs.parents.add(level ? descs.curpage : -1);
    descs.cursection = descs.sections.length()-1;
    if(!level) descs.curpage = descs.cursection;
}
ICOMMAND(0, descsection, "sis", (char *s, int *l, char *a), descsection(s, *l, a));

int numdescsections() { return descs.sections.length(); }
const char *getdescsection(int n, int &level, int &parent, const char *&about)
{
    if(!descs.sections.inrange(n)) { level = 0; parent = -1; about = ""; return ""; }
    level = descs.levels[n];
    parent = descs.parents[n];
    about = descs.abouts[n];
    return descs.sections[n];
}

int numdescs() { return descs.order.length(); }
ident *getdesc(int n, int &section)
{
    if(!descs.order.inrange(n)) { section = -1; return NULL; }
    section = descs.ordersections[n];
    return identmap.inrange(descs.order[n]) ? identmap[descs.order[n]] : NULL;
}

// the other ident of a Variant variable: name##alt for the Default one, the name without "alt" for the Alternate one
ident *variantsibling(ident *id)
{
    if(!id || !(id->flags&(IDF_VARIANT|IDF_VARIANTALT))) return NULL;
    string name;
    if(id->flags&IDF_VARIANTALT)
    {
        int len = strlen(id->name) - 3;
        if(len <= 0) return NULL;
        copystring(name, id->name, len+1);
    }
    else formatstring(name, "%salt", id->name);
    ident *sib = idents.access(name);
    return sib && sib->type == id->type && sib->flags&(id->flags&IDF_VARIANT ? IDF_VARIANTALT : IDF_VARIANT) ? sib : NULL;
}

static void setidentdesc(ident *id, const char *v, const char *f)
{
    if(!id->desc && v && *v)
    {
        descs.order.add(id->index);
        descs.ordersections.add(descs.cursection);
    }
    DELETEA(id->desc);
    if(v && *v) id->desc = newstring(v);
    id->fields.deletearrays();
    if(f && *f) explodelist(f, id->fields);
}

void setvardesc(const char *s, const char *v, const char *f)
{
    ident *id = idents.access(s);
    if(!id)
    {
        if(verbose) conoutf(colourred, "Adding description of %s failed as it is not available", s);
        return;
    }
    setidentdesc(id, v, f);
    // a Variant variable is described once, on its Default name, and its Alternate shares it
    if(id->flags&IDF_VARIANT) if(ident *alt = variantsibling(id))
    {
        if(!v || !*v) setidentdesc(alt, v, f);
        else
        {
            static const char suffix[] = " (Alternate)";
            size_t len = strlen(v);
            char *altdesc = newstring(len + sizeof(suffix) - 1);
            memcpy(altdesc, v, len);
            memcpy(&altdesc[len], suffix, sizeof(suffix));
            setidentdesc(alt, altdesc, f);
            delete[] altdesc;
        }
    }
}
ICOMMAND(0, setdesc, "sss", (char *s, char *t, char *f), setvardesc(s, t, f));

void setvarlevel(const char *s, int level)
{
    static string varname;
    if(strlen(s) < 3 || strncmp(s, "sv_", 3)) formatstring(varname, "sv_%s", s);
    else copystring(varname, s);
    ident *id = idents.access(varname);
    if(!id)
    {
        if(verbose) conoutf(colourred, "Setting level of %s failed as it is not available", s);
        return;
    }
    if(!(id->flags&IDF_SERVER))
    {
        if(verbose) conoutf(colourred, "Setting level of %s failed as it is not a server side variable", s);
        return;
    }
    id->level = level;
}
ICOMMAND(0, setvarlevel, "si", (char *s, int *level), setvarlevel(s, *level));

int getvar(const char *name)
{
    ident *id = idents.access(name);
    if(id) switch(id->type)
    {
        case ID_VAR: return *id->storage.i;
        case ID_FVAR: return int(*id->storage.f);
        case ID_SVAR: return parseint(*id->storage.s);
        case ID_ALIAS: return id->getint();
        default: break;
    }
    return 0;
}

float getfvar(const char *name)
{
    ident *id = idents.access(name);
    if(id) switch(id->type)
    {
        case ID_VAR: return float(*id->storage.i);
        case ID_FVAR: return *id->storage.f;
        case ID_SVAR: return parsefloat(*id->storage.s);
        case ID_ALIAS: return id->getfloat();
        default: break;
    }
    return 0.0f;
}

int getvartype(const char *name)
{
    ident *id = idents.access(name);
    if(!id) return -1;
    return id->type;
}

int getvarflags(const char *name)
{
    ident *id = idents.access(name);
    if(!id) return -1;
    return id->flags;
}

int getvarlevel(const char *name)
{
    ident *id = idents.access(name);
    if(!id) return -1;
    return id->level;
}

int getvarmin(const char *name)
{
    ident *id = idents.access(name);
    if(!id) return 0;
    if(id) switch(id->type)
    {
        case ID_VAR: return id->minval;
        case ID_FVAR: return int(id->minvalf);
    }
    return 0;
}

int getvarmax(const char *name)
{
    ident *id = idents.access(name);
    if(!id) return 0;
    if(id) switch(id->type)
    {
        case ID_VAR: return id->maxval;
        case ID_FVAR: return int(id->maxvalf);
    }
    return 0;
}

float getfvarmin(const char *name)
{
    ident *id = idents.access(name);
    if(id) switch(id->type)
    {
        case ID_VAR: return id->minval;
        case ID_FVAR: return id->minvalf;
    }
    return 0;
}

float getfvarmax(const char *name)
{
    ident *id = idents.access(name);
    if(id) switch(id->type)
    {
        case ID_VAR: return id->maxval;
        case ID_FVAR: return id->maxvalf;
    }
    return 0;
}

int getvardef(const char *name, bool rb)
{
    ident *id = getident(name);
    if(!id) return 0;
    switch(id->type)
    {
        case ID_VAR: return (rb ? id->bin : id->def).i;
        case ID_FVAR: return int((rb ? id->bin : id->def).f);
        case ID_SVAR: return atoi((rb ? id->bin : id->def).s);
        case ID_ALIAS: return id->getint();
        default: break;
    }
    return 0;
}

float getfvardef(const char *name, bool rb)
{
    ident *id = getident(name);
    if(!id) return 0.f;
    switch(id->type)
    {
        case ID_VAR: return float((rb ? id->bin : id->def).i);
        case ID_FVAR: return (rb ? id->bin : id->def).f;
        case ID_SVAR: return atof((rb ? id->bin : id->def).s);
        case ID_ALIAS: return id->getfloat();
        default: break;
    }
    return 0.f;
}

const char *getsvardef(const char *name, bool rb)
{
    ident *id = getident(name);
    if(!id) return "";
    switch(id->type)
    {
        case ID_VAR: return intstr((rb ? id->bin : id->def).i);
        case ID_FVAR: return floatstr((rb ? id->bin : id->def).f);
        case ID_SVAR: return (rb ? id->bin : id->def).s;
        case ID_ALIAS: return id->getstr();
        default: break;
    }
    return "";
}

const char *getvardesc(const char *name)
{
    ident *id = getident(name);
    if(!id || !id->desc) return "";
    return id->desc;
}

void getvarfields(const char *name, int prop)
{
    ident *id = getident(name);
    if(!id)
    {
        result("");
        return;
    }
    if(prop < 0) intret(id->fields.length());
    else if(id->fields.inrange(prop)) result(id->fields[prop]);
    else result("");
}

const char *getvarargs(const char *name)
{
    ident *id = getident(name);
    if(!id || !id->args) return "";
    return id->args;
}

ICOMMAND(IDF_SAFE, getvar, "s", (char *n), intret(getvar(n)));
ICOMMAND(IDF_SAFE, getvartype, "s", (char *n), intret(getvartype(n)));
ICOMMAND(IDF_SAFE, getvarflags, "s", (char *n), intret(getvarflags(n)));
ICOMMAND(IDF_SAFE, getvarlevel, "s", (char *n), intret(getvarlevel(n)));
ICOMMAND(IDF_SAFE, getvarmin, "s", (char *n), intret(getvarmin(n)));
ICOMMAND(IDF_SAFE, getvarmax, "s", (char *n), intret(getvarmax(n)));
ICOMMAND(IDF_SAFE, getfvarmin, "s", (char *s), floatret(getfvarmin(s)));
ICOMMAND(IDF_SAFE, getfvarmax, "s", (char *s), floatret(getfvarmax(s)));
ICOMMAND(IDF_SAFE, getvardef, "si", (char *n, int *b), intret(getvardef(n, *b!=0)));
ICOMMAND(IDF_SAFE, getfvardef, "si", (char *n, int *b), floatret(getfvardef(n, *b!=0)));
ICOMMAND(IDF_SAFE, getsvardef, "si", (char *n, int *b), result(getsvardef(n, *b!=0)));
ICOMMAND(IDF_SAFE, getvardesc, "s", (char *n), result(getvardesc(n)));
ICOMMAND(IDF_SAFE, getvarfields, "sb", (char *n, int *p), getvarfields(n, *p));
ICOMMAND(IDF_SAFE, getvarargs, "s", (char *n), result(getvarargs(n)));

VARR(intmin, INT_MIN);
VARR(intmax, INT_MAX);
FVARR(pi, PI);

bool identexists(const char *name) { return idents.access(name)!=NULL; }
ICOMMAND(IDF_SAFE, identexists, "s", (char *s), intret(identexists(s) ? 1 : 0));

ident *getident(const char *name) { return idents.access(name); }

void touchvar(const char *name)
{
    ident *id = idents.access(name);
    if(id) switch(id->type)
    {
        case ID_VAR:
        case ID_FVAR:
        case ID_SVAR:
            id->changed();
            break;
    }
}

const char *getalias(const char *name)
{
    ident *i = idents.access(name);
    return i && i->type==ID_ALIAS && (i->index >= MAXARGS || aliasstack->usedargs&(1<<i->index)) ? i->getstr() : "";
}

ICOMMAND(IDF_SAFE, getalias, "s", (char *s), result(getalias(s)));

ICOMMAND(IDF_SAFE, get, "s", (char *name),
{
    ident *i = idents.access(name);
    if(!i) return;

    switch(i->type)
    {
        case ID_ALIAS:
            if(i->index >= MAXARGS || aliasstack->usedargs&(1<<i->index)) result(i->getstr());
            else result("");
            return;

        case ID_VAR:
            intret(*i->storage.i);
            return;

        case ID_FVAR:
            floatret(*i->storage.f);
            return;

        case ID_SVAR:
            result(*i->storage.s);
            return;
    }

    result("");
});

// the Sandbox: Map script may only call Safe commands and set World variables or Safe ones, unless the engine lifted it
#define SANDBOXED(id, safe) ((identflags&(IDF_MAP|IDF_LIFTED)) == IDF_MAP && !((id)->flags&(safe)))

static vector<char *> sandboxdenials;

// what Map script is denied is skipped with an empty result, and said once per name for each map
void sandboxdeny(const char *name, const char *what)
{
    loopv(sandboxdenials) if(!strcmp(sandboxdenials[i], name)) return;
    sandboxdenials.add(newstring(name));
    defformatbigstring(msg, "Sandbox: Map script may not %s %s", what, name);
    scripterror(msg, false, colourorange);
}

void clearsandboxdenials()
{
    sandboxdenials.deletearrays();
}

sandboxbudget sandboxsteps = { SANDBOX_STEPS, 0, 0, false };

bool sandboxspent() { return sandboxsteps.spent && (identflags&(IDF_MAP|IDF_LIFTED)) == IDF_MAP; }

// as on_update runs every frame, one that never ends would use up its steps every frame, so it is emptied until the map loads again
void sandboxstop(ident *id)
{
    if(!id || id->type != ID_ALIAS || !(id->flags&IDF_MAP)) return;
    defformatbigstring(msg, "Sandbox: Map script %s used up its steps and won't run again until the map loads", id->name);
    conoutf(colourorange, "%s", msg);
    WITHMAP(alias(id->name, "", true, true));
}

static void sandboxspend()
{
    sandboxsteps.used = sandboxsteps.limit;
    if(sandboxsteps.spent) return;
    sandboxsteps.spent = true;
    defformatbigstring(msg, "Sandbox: Map script ran more than %d steps and was stopped", sandboxsteps.limit);
    scripterror(msg, false, colourorange);
}

#ifndef STANDALONE
#define CHECKVAR(argstr) \
    if(!versioning) \
    { \
        if(!(identflags&IDF_MAP) && !editmode && id->flags&IDF_MAP && !(id->flags&IDF_REWRITE)) \
        { \
            printeditonly(id); \
            return; \
        } \
        if(SANDBOXED(id, IDF_MAP|IDF_SAFE)) \
        { \
            sandboxdeny(id->name, "set"); \
            return; \
        } \
        if(id->flags&IDF_CLIENT) \
        { \
            if((identflags&IDF_MAP) && !(id->flags&IDF_MAP)) \
            { \
                sandboxdeny(id->name, "set"); \
                return; \
            } \
            if(client::sendcmd(2, id->name, argstr)) return; \
        } \
    }
#else
// a server has no World variables or editing, but anything it runs in the Sandbox is held to it all the same
#define CHECKVAR(argstr) \
    if(SANDBOXED(id, IDF_MAP|IDF_SAFE)) \
    { \
        sandboxdeny(id->name, "set"); \
        return; \
    }
#endif

void setvarchecked(ident *id, int val)
{
    if(id->flags&IDF_READONLY) printreadonly(id);
    else
    {
        CHECKVAR(intstr(val))
        val = clampvar(id, val, id->minval, id->maxval);
        *id->storage.i = val;
        if(versioning)
        {
            id->def.i = val;
            if(versioning == 2) id->bin.i = val;
        }
        id->changed();                                             // call trigger function if available
#ifndef STANDALONE
        client::editvar(id, !(identflags&IDF_MAP));
        if(versioning && id->flags&IDF_SERVER) setvar(&id->name[3], val);
#endif
        if(consolevars >= (consolerun ? 1 : 2)) printvar(id);
    }
}

static inline void setvarchecked(ident *id, tagval *args, int numargs)
{
    int val = forceint(args[0]);
    if(id->flags&IDF_HEX && numargs > 1)
    {
        val = (val << 16) | (forceint(args[1])<<8);
        if(numargs > 2) val |= forceint(args[2]);
    }
    setvarchecked(id, val);
}

void setfvarchecked(ident *id, float val)
{
    if(id->flags&IDF_READONLY) printreadonly(id);
    else
    {
        CHECKVAR(floatstr(val))
        val = clampfvar(id, val, id->minvalf, id->maxvalf);
        *id->storage.f = val;
        if(versioning)
        {
            id->def.f = val;
            if(versioning == 2) id->bin.f = val;
        }
        id->changed();
#ifndef STANDALONE
        client::editvar(id, !(identflags&IDF_MAP));
        if(versioning && id->flags&IDF_SERVER) setfvar(&id->name[3], val, true);
#endif
        if(consolevars >= (consolerun ? 1 : 2)) printvar(id);
    }
}

void setsvarchecked(ident *id, const char *val)
{
    if(id->flags&IDF_READONLY) printreadonly(id);
    else
    {
        CHECKVAR(val)
        freeidentstr(*id->storage.s);
        *id->storage.s = newstring(val);
        if(versioning)
        {
            freeidentstr(id->def.s);
            id->def.s = newstring(val);
            if(versioning == 2)
            {
                freeidentstr(id->bin.s);
                id->bin.s = newstring(val);
            }
        }
        id->changed();
#ifndef STANDALONE
        client::editvar(id, !(identflags&IDF_MAP));
        if(versioning && id->flags&IDF_SERVER) setsvar(&id->name[3], val, true);
#endif
        if(consolevars >= (consolerun ? 1 : 2)) printvar(id);
    }
}

ICOMMAND(IDF_SAFE, set, "rT", (ident *id, tagval *v),
{
    switch(id->type)
    {
        case ID_ALIAS:
            if(id->index < MAXARGS) setarg(*id, *v); else setalias(*id, *v, (identflags&IDF_MAP)!=0);
            v->type = VAL_NULL;
            break;
        case ID_VAR:
            setvarchecked(id, forceint(*v));
            break;
        case ID_FVAR:
            setfvarchecked(id, forcefloat(*v));
            break;
        case ID_SVAR:
            setsvarchecked(id, forcestr(*v));
            break;
        case ID_COMMAND:
            if(id->flags&IDF_EMUVAR)
            {
                execute(id, v, 1);
                v->type = VAL_NULL;
                if(consolevars >= (consolerun ? 1 : 2)) printvar(id);
                break;
            }
            // fall through
        default:
            debugcode("Cannot redefine builtin %s with an alias (%d [%d])", id->name, id->type, id->flags);
            break;
    }
});

bool addcommand(const char *name, identfun fun, const char *args, int type, int flags, int level)
{
    uint argmask = 0;
    int numargs = 0;
    bool limit = true;
    if(args) for(const char *fmt = args; *fmt; fmt++) switch(*fmt)
    {
        case 'i': case 'b': case 'f': case 'g': case 'F': case 't': case 'T': case 'E': case 'N': case 'D': if(numargs < MAXARGS) numargs++; break;
        case '$': flags |= IDF_EMUVAR; // fall through
        case 'S': case 's': case 'e': case 'r': if(numargs < MAXARGS) { argmask |= 1<<numargs; numargs++; } break;
        case '1': case '2': case '3': case '4': if(numargs < MAXARGS) fmt -= *fmt-'0'+1; break;
        case 'C': case 'V': limit = false; break;
        default: fatal("Builtin %s declared with illegal type: %s", name, args); break;
    }
    if(limit && numargs > MAXCOMARGS) fatal("Builtin %s declared with too many args: %d", name, numargs);
    addident(ident(type, name, args, argmask, numargs, fun, flags, level));
    return false;
}

const char *parsestring(const char *p)
{
    for(; *p; p++) switch(*p)
    {
        case '\r':
        case '\n':
        case '\"':
            return p;
        case '^':
            if(*++p) break;
            return p;
    }
    return p;
}

int unescapestring(char *dst, const char *src, const char *end)
{
    char *start = dst;
    while(src < end)
    {
        int c = *src++;
        if(c == '^')
        {
            if(src >= end) break;
            int e = *src++;
            switch(e)
            {
                case 'n': *dst++ = '\n'; break;
                case 'r': *dst++ = '\r'; break;
                case 't': *dst++ = '\t'; break;
                case 'f': *dst++ = '\f'; break;
                default: *dst++ = e; break;
            }
        }
        else *dst++ = c;
    }
    *dst = '\0';
    return dst - start;
}

static char *conc(vector<char> &buf, tagval *v, int n, bool space, const char *prefix = NULL, int prefixlen = 0)
{
    if(prefix)
    {
        buf.put(prefix, prefixlen);
        if(space && n) buf.add(' ');
    }
    loopi(n)
    {
        const char *s = "";
        int len = 0;
        switch(v[i].type)
        {
            case VAL_INT: s = intstr(v[i].i); break;
            case VAL_FLOAT: s = floatstr(v[i].f); break;
            case VAL_STR: case VAL_CSTR: s = v[i].s; break;
            case VAL_MACRO: s = v[i].s; len = v[i].code[-1]>>8; goto haslen;
        }
        len = int(strlen(s));
    haslen:
        buf.put(s, len);
        if(i == n-1) break;
        if(space) buf.add(' ');
    }
    buf.add('\0');
    return buf.getbuf();
}

char *conc(tagval *v, int n, bool space, const char *prefix, int prefixlen)
{
    CSPERFINC(conc);
    static int vlen[MAXARGS*2];
    static char numbuf[3*MAXSTRLEN];
    int len = prefixlen, numlen = 0, i = 0;
    for(; i < n; i++) switch(v[i].type)
    {
        case VAL_MACRO: len += (vlen[i] = v[i].code[-1]>>8); break;
        case VAL_STR: case VAL_CSTR: len += (vlen[i] = int(strlen(v[i].s))); break;
        case VAL_INT:
            if(numlen + MAXSTRLEN > int(sizeof(numbuf))) goto overflow;
            intformat(&numbuf[numlen], v[i].i);
            numlen += (vlen[i] = strlen(&numbuf[numlen]));
            break;
        case VAL_FLOAT:
            if(numlen + MAXSTRLEN > int(sizeof(numbuf))) goto overflow;
            floatformat(&numbuf[numlen], v[i].f);
            numlen += (vlen[i] = strlen(&numbuf[numlen]));
            break;
        default: vlen[i] = 0; break;
    }
overflow:
    if(space) len += max(prefix ? i : i-1, 0);
    char *buf = newstring(len + numlen);
    int offset = 0, numoffset = 0;
    if(prefix)
    {
        memcpy(buf, prefix, prefixlen);
        offset += prefixlen;
        if(space && i) buf[offset++] = ' ';
    }
    loopj(i)
    {
        if(v[j].type == VAL_INT || v[j].type == VAL_FLOAT)
        {
            memcpy(&buf[offset], &numbuf[numoffset], vlen[j]);
            numoffset += vlen[j];
        }
        else if(vlen[j]) memcpy(&buf[offset], v[j].s, vlen[j]);
        offset += vlen[j];
        if(j==i-1) break;
        if(space) buf[offset++] = ' ';
    }
    buf[offset] = '\0';
    if(i < n)
    {
        char *morebuf = conc(&v[i], n-i, space, buf, offset);
        delete[] buf;
        return morebuf;
    }
    return buf;
}

static inline void skipcomments(const char *&p)
{
    for(;;)
    {
        p += strspn(p, " \t\r");
        if(p[0]!='/' || p[1]!='/') break;
        p += strcspn(p, "\n\0");
    }
}

static vector<char> strbuf[MAXRET];
static int stridx = 0;

static inline void cutstring(const char *&p, stringslice &s)
{
    p++;
    const char *end = parsestring(p);
    int maxlen = int(end-p) + 1;

    stridx = (stridx + 1)%MAXRET;
    vector<char> &buf = strbuf[stridx];
    if(buf.alen < maxlen) buf.growbuf(maxlen);

    s.str = buf.buf;
    s.len = unescapestring(buf.buf, p, end);
    p = end;
    if(*p=='\"') p++;
}

static inline char *cutstring(const char *&p)
{
    p++;
    const char *end = parsestring(p);
    char *buf = newstring(end-p);
    unescapestring(buf, p, end);
    p = end;
    if(*p=='\"') p++;
    return buf;
}

char *parsetext(const char *&p)
{
    p += strspn(p, " \t\r\n");
    if(!*p) return NULL;
    if(*p == '"') return cutstring(p);
    const char *start = p;
    p += strcspn(p, " \t\r\n");
    return newstring(start, p-start);
}

static inline const char *parseword(const char *p)
{
    const int maxbrak = 100;
    static char brakstack[maxbrak];
    int brakdepth = 0;
    for(;; p++)
    {
        p += strcspn(p, "\"/;()[] \t\r\n\0");
        switch(p[0])
        {
            case '"': case ';': case ' ': case '\t': case '\r': case '\n': case '\0': return p;
            case '/': if(p[1] == '/') return p; break;
            case '[': case '(': if(brakdepth >= maxbrak) return p; brakstack[brakdepth++] = p[0]; break;
            case ']': if(brakdepth <= 0 || brakstack[--brakdepth] != '[') return p; break;
            case ')': if(brakdepth <= 0 || brakstack[--brakdepth] != '(') return p; break;
        }
    }
    return p;
}

static inline void cutword(const char *&p, stringslice &s)
{
    s.str = p;
    p = parseword(p);
    s.len = int(p-s.str);
}

static inline char *cutword(const char *&p)
{
    const char *word = p;
    p = parseword(p);
    return p!=word ? newstring(word, p-word) : NULL;
}

#define retcode(type, defaultret) ((type) >= VAL_ANY ? ((type) == VAL_CSTR ? RET_STR : (defaultret)) : (type) << CODE_RET)
#define retcodeint(type) retcode(type, RET_INT)
#define retcodefloat(type) retcode(type, RET_FLOAT)
#define retcodeany(type) retcode(type, 0)
#define retcodestr(type) ((type) >= VAL_ANY ? RET_STR : (type) << CODE_RET)

static inline void compilestr(vector<uint> &code, const char *word, int len, bool macro = false)
{
    if(len <= 3 && !macro)
    {
        uint op = CODE_VALI|RET_STR;
        loopi(len) op |= uint(uchar(word[i]))<<((i+1)*8);
        code.add(op);
        return;
    }
    code.add((macro ? CODE_MACRO : CODE_VAL|RET_STR)|(len<<8));
    code.put((const uint *)word, len/sizeof(uint));
    size_t endlen = len%sizeof(uint);
    union
    {
        char c[sizeof(uint)];
        uint u;
    } end;
    end.u = 0;
    memcpy(end.c, word + len - endlen, endlen);
    code.add(end.u);
}

static inline void compilestr(vector<uint> &code) { code.add(CODE_VALI|RET_STR); }
static inline void compilestr(vector<uint> &code, const stringslice &word, bool macro = false) { compilestr(code, word.str, word.len, macro); }
static inline void compilestr(vector<uint> &code, const char *word, bool macro = false) { compilestr(code, word, int(strlen(word)), macro); }

static inline void compileunescapestring(vector<uint> &code, const char *&p, bool macro = false)
{
    p++;
    const char *end = parsestring(p);
    code.add(macro ? CODE_MACRO : CODE_VAL|RET_STR);
    char *buf = (char *)code.reserve(int(end-p)/sizeof(uint) + 1).buf;
    int len = unescapestring(buf, p, end);
    memset(&buf[len], 0, sizeof(uint) - len%sizeof(uint));
    code.last() |= len<<8;
    code.advance(len/sizeof(uint) + 1);
    p = end;
    if(*p == '\"') p++;
}

static inline void compileint(vector<uint> &code, int i = 0)
{
    if(i >= -0x800000 && i <= 0x7FFFFF)
        code.add(CODE_VALI|RET_INT|(i<<8));
    else
    {
        code.add(CODE_VAL|RET_INT);
        code.add(i);
    }
}

static inline void compilenull(vector<uint> &code)
{
    code.add(CODE_VALI|RET_NULL);
}

static uint emptyblock[VAL_ANY][2] =
{
    { CODE_START + 0x100, CODE_EXIT|RET_NULL },
    { CODE_START + 0x100, CODE_EXIT|RET_INT },
    { CODE_START + 0x100, CODE_EXIT|RET_FLOAT },
    { CODE_START + 0x100, CODE_EXIT|RET_STR }
};

static inline void compileblock(vector<uint> &code)
{
    code.add(CODE_EMPTY);
}

static void compilestatements(vector<uint> &code, const char *&p, int rettype, int brak = '\0', int prevargs = 0);

static inline const char *compileblock(vector<uint> &code, const char *p, int rettype = RET_NULL, int brak = '\0')
{
    int start = code.length();
    code.add(CODE_BLOCK);
    code.add(CODE_OFFSET|((start+2)<<8));
    if(p) compilestatements(code, p, VAL_ANY, brak);
    if(code.length() > start + 2)
    {
        code.add(CODE_EXIT|rettype);
        code[start] |= uint(code.length() - (start + 1))<<8;
    }
    else
    {
        code.setsize(start);
        code.add(CODE_EMPTY|rettype);
    }
    return p;
}

static inline void compileident(vector<uint> &code, ident *id = dummyident)
{
    code.add((id->index < MAXARGS ? CODE_IDENTARG : CODE_IDENT)|(id->index<<8));
}

static inline void compileident(vector<uint> &code, const stringslice &word, bool local = false)
{
    compileident(code, newident(word, (local ? IDF_LOCAL : 0)|IDF_UNKNOWN)); // keep track of locals
}

static inline void compileint(vector<uint> &code, const stringslice &word)
{
    compileint(code, word.len ? parseint(word.str) : 0);
}

static inline void compilefloat(vector<uint> &code, float f = 0.0f)
{
    if(int(f) == f && f >= -0x800000 && f <= 0x7FFFFF)
        code.add(CODE_VALI|RET_FLOAT|(int(f)<<8));
    else
    {
        union { float f; uint u; } conv;
        conv.f = f;
        code.add(CODE_VAL|RET_FLOAT);
        code.add(conv.u);
    }
}

static inline void compilefloat(vector<uint> &code, const stringslice &word)
{
    compilefloat(code, word.len ? parsefloat(word.str) : 0.0f);
}

static inline bool getbool(const char *s)
{
    switch(s[0])
    {
        case '+': case '-':
            switch(s[1])
            {
                case '0': break;
                case '.': return !isdigit(s[2]) || parsefloat(s) != 0;
                default: return true;
            }
            // fall-through
        case '0':
        {
            char *end;
            int val = int(strtoul((char *)s, &end, 0));
            if(val) return true;
            switch(*end)
            {
                case 'e': case '.': return parsefloat(s) != 0;
                default: return false;
            }
        }
        case '.': return !isdigit(s[1]) || parsefloat(s) != 0;
        case '\0': return false;
        default: return true;
    }
}

static inline bool getbool(const tagval &v)
{
    switch(v.type)
    {
        case VAL_FLOAT: return v.f!=0;
        case VAL_INT: return v.i!=0;
        case VAL_STR: case VAL_MACRO: case VAL_CSTR: return getbool(v.s);
        default: return false;
    }
}

static inline void compileval(vector<uint> &code, int wordtype, const stringslice &word = stringslice(NULL, 0))
{
    switch(wordtype)
    {
        case VAL_CANY: if(word.len) compilestr(code, word, true); else compilenull(code); break;
        case VAL_CSTR: compilestr(code, word, true); break;
        case VAL_ANY: if(word.len) compilestr(code, word); else compilenull(code); break;
        case VAL_STR: compilestr(code, word); break;
        case VAL_FLOAT: compilefloat(code, word); break;
        case VAL_INT: compileint(code, word); break;
        case VAL_COND: if(word.len) compileblock(code, word.str); else compilenull(code); break;
        case VAL_CODE: compileblock(code, word.str); break;
        case VAL_IDENT: case VAL_LOCAL: compileident(code, word, wordtype == VAL_LOCAL); break;
        default: break;
    }
}

static stringslice unusedword(NULL, 0);
static bool compilearg(vector<uint> &code, const char *&p, int wordtype, int prevargs = MAXRESULTS, stringslice &word = unusedword);

static void compilelookup(vector<uint> &code, const char *&p, int ltype, int prevargs = MAXRESULTS)
{
    stringslice lookup;
    switch(*++p)
    {
        case '(':
        case '[':
            if(!compilearg(code, p, VAL_CSTR, prevargs)) goto invalid;
            break;
        case '$':
            compilelookup(code, p, VAL_CSTR, prevargs);
            break;
        case '\"':
            cutstring(p, lookup);
            goto lookupid;
        default:
        {
            cutword(p, lookup);
            if(!lookup.len) goto invalid;
        lookupid:
            ident *id = newident(lookup, IDF_UNKNOWN);
            if(id) switch(id->type)
            {
                case ID_VAR:
                    code.add(CODE_IVAR|retcodeint(ltype)|(id->index<<8));
                    switch(ltype)
                    {
                        case VAL_POP: code.pop(); break;
                        case VAL_CODE: code.add(CODE_COMPILE); break;
                        case VAL_IDENT: case VAL_LOCAL: code.add(CODE_IDENTU); break;
                    }
                    return;
                case ID_FVAR:
                    code.add(CODE_FVAR|retcodefloat(ltype)|(id->index<<8));
                    switch(ltype)
                    {
                        case VAL_POP: code.pop(); break;
                        case VAL_CODE: code.add(CODE_COMPILE); break;
                        case VAL_IDENT: case VAL_LOCAL: code.add(CODE_IDENTU); break;
                    }
                    return;
                case ID_SVAR:
                    switch(ltype)
                    {
                        case VAL_POP: return;
                        case VAL_CANY: case VAL_CSTR: case VAL_CODE: case VAL_IDENT: case VAL_LOCAL: case VAL_COND:
                            code.add(CODE_SVARM|(id->index<<8));
                            break;
                        default:
                            code.add(CODE_SVAR|retcodestr(ltype)|(id->index<<8));
                            break;
                    }
                    goto done;
                case ID_ALIAS:
                    switch(ltype)
                    {
                        case VAL_POP: return;
                        case VAL_CANY: case VAL_COND:
                            code.add((id->index < MAXARGS ? CODE_LOOKUPMARG : CODE_LOOKUPM)|(id->index<<8));
                            break;
                        case VAL_CSTR: case VAL_CODE: case VAL_IDENT: case VAL_LOCAL:
                            code.add((id->index < MAXARGS ? CODE_LOOKUPMARG : CODE_LOOKUPM)|RET_STR|(id->index<<8));
                            break;
                        default:
                            code.add((id->index < MAXARGS ? CODE_LOOKUPARG : CODE_LOOKUP)|retcodestr(ltype)|(id->index<<8));
                            break;
                    }
                    goto done;
                case ID_COMMAND:
                {
                    int comtype = CODE_COM, numargs = 0;
                    if(prevargs >= MAXRESULTS) code.add(CODE_ENTER);
                    for(const char *fmt = id->args; *fmt; fmt++) switch(*fmt)
                    {
                        case 'S': compilestr(code); numargs++; break;
                        case 's': compilestr(code, NULL, 0, true); numargs++; break;
                        case 'i': compileint(code); numargs++; break;
                        case 'b': compileint(code, INT_MIN); numargs++; break;
                        case 'f': compilefloat(code); numargs++; break;
                        case 'g': compilefloat(code, -FLT_MAX); numargs++; break;
                        case 'F': code.add(CODE_DUP|RET_FLOAT); numargs++; break;
                        case 'E':
                        case 'T':
                        case 't': compilenull(code); numargs++; break;
                        case 'e': compileblock(code); numargs++; break;
                        case 'r': compileident(code); numargs++; break;
                        case '$': compileident(code, id); numargs++; break;
                        case 'N': compileint(code, -1); numargs++; break;
#ifndef STANDALONE
                        case 'D': comtype = CODE_COMD; numargs++; break;
#endif
                        case 'C': comtype = CODE_COMC; goto compilecomv;
                        case 'V': comtype = CODE_COMV; goto compilecomv;
                        case '1': case '2': case '3': case '4': break;
                    }
                    code.add(comtype|retcodeany(ltype)|(id->index<<8));
                    code.add((prevargs >= MAXRESULTS ? CODE_EXIT : CODE_RESULT_ARG) | retcodeany(ltype));
                    goto done;
                compilecomv:
                    code.add(comtype|retcodeany(ltype)|(numargs<<8)|(id->index<<13));
                    code.add((prevargs >= MAXRESULTS ? CODE_EXIT : CODE_RESULT_ARG) | retcodeany(ltype));
                    goto done;
                }
                default: goto invalid;
            }
            compilestr(code, lookup, true);
            break;
        }
    }
    switch(ltype)
    {
        case VAL_CANY: case VAL_COND:
            code.add(CODE_LOOKUPMU);
            break;
        case VAL_CSTR: case VAL_CODE: case VAL_IDENT: case VAL_LOCAL:
            code.add(CODE_LOOKUPMU|RET_STR);
            break;
        default:
            code.add(CODE_LOOKUPU|retcodeany(ltype));
            break;
    }
done:
    switch(ltype)
    {
        case VAL_POP: code.add(CODE_POP); break;
        case VAL_CODE: code.add(CODE_COMPILE); break;
        case VAL_COND: code.add(CODE_COND); break;
        case VAL_IDENT: case VAL_LOCAL: code.add(CODE_IDENTU); break;
    }
    return;
invalid:
    switch(ltype)
    {
        case VAL_POP: break;
        case VAL_NULL: case VAL_ANY: case VAL_CANY: case VAL_WORD: case VAL_COND: compilenull(code); break;
        default: compileval(code, ltype); break;
    }
}

static bool compileblockstr(vector<uint> &code, const char *str, const char *end, bool macro)
{
    int start = code.length(), line = insource(str) ? sourceline(str) : 0;
    code.add(macro ? CODE_MACRO : CODE_VAL|RET_STR);
    char *buf = (char *)code.reserve((end-str)/sizeof(uint)+1).buf;
    int len = 0;
    while(str < end)
    {
        int n = strcspn(str, "\r/\"@]\0");
        memcpy(&buf[len], str, n);
        len += n;
        str += n;
        switch(*str)
        {
            case '\r': str++; break;
            case '\"':
            {
                const char *start = str;
                str = parsestring(str+1);
                if(*str=='\"') str++;
                memcpy(&buf[len], start, str-start);
                len += str-start;
                break;
            }
            case '/':
                if(str[1] == '/')
                {
                    size_t comment = strcspn(str, "\n\0");
                    if (iscubepunct(str[2]))
                    {
                        memcpy(&buf[len], str, comment);
                        len += comment;
                    }
                    str += comment;
                }
                else buf[len++] = *str++;
                break;
            case '@':
            case ']':
                if(str < end) { buf[len++] = *str++; break; }
            case '\0': goto done;
        }
    }
done:
    memset(&buf[len], '\0', sizeof(uint)-len%sizeof(uint));
    code.advance(len/sizeof(uint)+1);
    code[start] |= len<<8;
    if(line && code.length() > start) addlinerec(start, code.length(), line);
    return true;
}

static bool compileblocksub(vector<uint> &code, const char *&p, int prevargs)
{
    stringslice lookup;
    switch(*p)
    {
        case '(':
            if(!compilearg(code, p, VAL_CANY, prevargs)) return false;
            break;
        case '[':
            if(!compilearg(code, p, VAL_CSTR, prevargs)) return false;
            code.add(CODE_LOOKUPMU);
            break;
        case '\"':
            cutstring(p, lookup);
            goto lookupid;
        default:
        {
            lookup.str = p;
            while(iscubealnum(*p) || *p=='_') p++;
            lookup.len = int(p-lookup.str);
            if(!lookup.len) return false;
        lookupid:
            ident *id = newident(lookup, IDF_UNKNOWN);
            if(id) switch(id->type)
            {
                case ID_VAR: code.add(CODE_IVAR|(id->index<<8)); goto done;
                case ID_FVAR: code.add(CODE_FVAR|(id->index<<8)); goto done;
                case ID_SVAR: code.add(CODE_SVARM|(id->index<<8)); goto done;
                case ID_ALIAS: code.add((id->index < MAXARGS ? CODE_LOOKUPMARG : CODE_LOOKUPM)|(id->index<<8)); goto done;
            }
            compilestr(code, lookup, true);
            code.add(CODE_LOOKUPMU);
        done:
            break;
        }
    }
    return true;
}

static void compileblockmain(vector<uint> &code, const char *&p, int wordtype, int prevargs)
{
    const char *line = p, *start = p;
    int concs = 0;
    for(int brak = 1; brak;)
    {
        p += strcspn(p, "@\"/[]\0");
        int c = *p++;
        switch(c)
        {
            case '\0':
                debugcodeline(line, "Missing \"]\"");
                p--;
                goto done;
            case '\"':
                p = parsestring(p);
                if(*p=='\"') p++;
                break;
            case '/':
                if(*p=='/') p += strcspn(p, "\n\0");
                break;
            case '[': brak++; break;
            case ']': brak--; break;
            case '@':
            {
                const char *esc = p;
                while(*p == '@') p++;
                int level = p - (esc - 1);
                if(brak > level) continue;
                else if(brak < level) debugcodeline(line, "Too many @s");
                if(!concs && prevargs >= MAXRESULTS) code.add(CODE_ENTER);
                if(concs + 2 > MAXARGS)
                {
                    code.add(CODE_CONCW|RET_STR|(concs<<8));
                    concs = 1;
                }
                if(compileblockstr(code, start, esc-1, true)) concs++;
                if(compileblocksub(code, p, prevargs + concs)) concs++;
                if(concs) start = p;
                else if(prevargs >= MAXRESULTS) code.pop();
                break;
            }
        }
    }
done:
    if(p-1 > start)
    {
        if(!concs) switch(wordtype)
        {
            case VAL_POP:
                return;
            case VAL_CODE: case VAL_COND:
                p = compileblock(code, start, RET_NULL, ']');
                return;
            case VAL_IDENT: case VAL_LOCAL:
                compileident(code, stringslice(start, p-1), wordtype == VAL_LOCAL);
                return;
        }
        switch(wordtype)
        {
            case VAL_CSTR: case VAL_CODE: case VAL_IDENT: case VAL_LOCAL: case VAL_CANY: case VAL_COND:
                compileblockstr(code, start, p-1, true);
                break;
            default:
                compileblockstr(code, start, p-1, concs > 0);
                break;
        }
        if(concs > 1) concs++;
    }
    if(concs)
    {
        if(prevargs >= MAXRESULTS)
        {
            code.add(CODE_CONCM|retcodeany(wordtype)|(concs<<8));
            code.add(CODE_EXIT|retcodeany(wordtype));
        }
        else code.add(CODE_CONCW|retcodeany(wordtype)|(concs<<8));
    }
    switch(wordtype)
    {
        case VAL_POP: if(concs || p-1 > start) code.add(CODE_POP); break;
        case VAL_COND: if(!concs && p-1 <= start) compilenull(code); else code.add(CODE_COND); break;
        case VAL_CODE: if(!concs && p-1 <= start) compileblock(code); else code.add(CODE_COMPILE); break;
        case VAL_IDENT: case VAL_LOCAL: if(!concs && p-1 <= start) compileident(code); else code.add(CODE_IDENTU); break;
        case VAL_CSTR: case VAL_CANY:
            if(!concs && p-1 <= start) compilestr(code, NULL, 0, true);
            break;
        case VAL_STR: case VAL_NULL: case VAL_ANY: case VAL_WORD:
            if(!concs && p-1 <= start) compilestr(code);
            break;
        default:
            if(!concs)
            {
                if(p-1 <= start) compileval(code, wordtype);
                else code.add(CODE_FORCE|(wordtype<<CODE_RET));
            }
            break;
    }
}

static bool compilearg(vector<uint> &code, const char *&p, int wordtype, int prevargs, stringslice &word)
{
    skipcomments(p);
    switch(*p)
    {
        case '\"':
            switch(wordtype)
            {
                case VAL_POP:
                    p = parsestring(p+1);
                    if(*p == '\"') p++;
                    break;
                case VAL_COND:
                {
                    char *s = cutstring(p);
                    if(s[0]) compileblock(code, s);
                    else compilenull(code);
                    delete[] s;
                    break;
                }
                case VAL_CODE:
                {
                    char *s = cutstring(p);
                    compileblock(code, s);
                    delete[] s;
                    break;
                }
                case VAL_WORD:
                    cutstring(p, word);
                    break;
                case VAL_ANY:
                case VAL_STR:
                    compileunescapestring(code, p);
                    break;
                case VAL_CANY:
                case VAL_CSTR:
                    compileunescapestring(code, p, true);
                    break;
                default:
                {
                    stringslice s;
                    cutstring(p, s);
                    compileval(code, wordtype, s);
                    break;
                }
            }
            return true;
        case '$': compilelookup(code, p, wordtype, prevargs); return true;
        case '(':
            p++;
            if(prevargs >= MAXRESULTS)
            {
                code.add(CODE_ENTER);
                compilestatements(code, p, wordtype > VAL_ANY ? VAL_CANY : VAL_ANY, ')');
                code.add(CODE_EXIT|retcodeany(wordtype));
            }
            else
            {
                int start = code.length();
                compilestatements(code, p, wordtype > VAL_ANY ? VAL_CANY : VAL_ANY, ')', prevargs);
                if(code.length() > start) code.add(CODE_RESULT_ARG|retcodeany(wordtype));
                else { compileval(code, wordtype); return true; }
            }
            switch(wordtype)
            {
                case VAL_POP: code.add(CODE_POP); break;
                case VAL_COND: code.add(CODE_COND); break;
                case VAL_CODE: code.add(CODE_COMPILE); break;
                case VAL_IDENT: case VAL_LOCAL: code.add(CODE_IDENTU); break;
            }
            return true;
        case '[':
            p++;
            compileblockmain(code, p, wordtype, prevargs);
            return true;
        default:
            switch(wordtype)
            {
                case VAL_POP:
                {
                    const char *s = p;
                    p = parseword(p);
                    return p != s;
                }
                case VAL_COND:
                {
                    char *s = cutword(p);
                    if(!s) return false;
                    compileblock(code, s);
                    delete[] s;
                    return true;
                }
                case VAL_CODE:
                {
                    char *s = cutword(p);
                    if(!s) return false;
                    compileblock(code, s);
                    delete[] s;
                    return true;
                }
                case VAL_WORD:
                    cutword(p, word);
                    return word.len!=0;
                default:
                {
                    stringslice s;
                    cutword(p, s);
                    if(!s.len) return false;
                    compileval(code, wordtype, s);
                    return true;
                }
            }
    }
}

static void compilestatements(vector<uint> &code, const char *&p, int rettype, int brak, int prevargs)
{
    const char *line = p;
    stringslice idname;
    int numargs, stmtstart, stmtrec;
    for(;;)
    {
        skipcomments(p);
        stmtstart = code.length();
        // the record is made now and finished at the end, so it comes before those of the blocks inside it
        stmtrec = insource(p) ? linerecs.length() : -1;
        if(stmtrec >= 0) addlinerec(stmtstart, stmtstart+1, sourceline(p));
        idname.str = NULL;
        bool more = compilearg(code, p, VAL_WORD, prevargs, idname);
        if(!more) goto endstatement;
        skipcomments(p);
        if(p[0] == '=') switch(p[1])
        {
            case '/': if(p[2] != '/') break;
            case ';': case ' ': case '\t': case '\r': case '\n': case '\0':
            {
                p++;
                if(idname.str)
                {
                    ident *id = newident(idname, IDF_UNKNOWN);
                    if(id) switch(id->type)
                    {
                        case ID_ALIAS:
                            if(!(more = compilearg(code, p, VAL_ANY, prevargs))) compilestr(code);
                            code.add((id->index < MAXARGS ? CODE_ALIASARG : CODE_ALIAS)|(id->index<<8));
                            goto endstatement;
                        case ID_VAR:
                            if(!(more = compilearg(code, p, VAL_INT, prevargs))) compileint(code);
                            code.add(CODE_IVAR1|(id->index<<8));
                            goto endstatement;
                        case ID_FVAR:
                            if(!(more = compilearg(code, p, VAL_FLOAT, prevargs))) compilefloat(code);
                            code.add(CODE_FVAR1|(id->index<<8));
                            goto endstatement;
                        case ID_SVAR:
                            if(!(more = compilearg(code, p, VAL_CSTR, prevargs))) compilestr(code);
                            code.add(CODE_SVAR1|(id->index<<8));
                            goto endstatement;
                        case ID_COMMAND:
                            if(id->flags&IDF_EMUVAR) goto compilecommand;
                            break;
                    }
                    compilestr(code, idname, true);
                }
                if(!(more = compilearg(code, p, VAL_ANY))) compilestr(code);
                code.add(CODE_ALIASU);
                goto endstatement;
            }
        }
    compilecommand:
        numargs = 0;
        if(!idname.str)
        {
        noid:
            while(numargs < MAXARGS && (more = compilearg(code, p, VAL_CANY, prevargs+numargs))) numargs++;
            code.add(CODE_CALLU|(numargs<<8));
        }
        else
        {
            ident *id = idents.access(idname);
            if(!id || (id->flags&IDF_REWRITE && (!(identflags&IDF_MAP) || !(id->flags&IDF_MAP))))
            {
                if(!checknumber(idname)) { compilestr(code, idname, true); goto noid; }
                switch(rettype)
                {
                    case VAL_ANY:
                    case VAL_CANY:
                    {
                        char *end = (char *)idname.str;
                        int val = int(strtoul(idname.str, &end, 0));
                        if(end < idname.end()) compilestr(code, idname, rettype==VAL_CANY);
                        else compileint(code, val);
                        break;
                    }
                    default:
                        compileval(code, rettype, idname);
                        break;
                }
                code.add(CODE_RESULT);
            }
            else switch(id->type)
            {
                case ID_ALIAS:
                    while(numargs < MAXARGS && (more = compilearg(code, p, VAL_ANY, prevargs+numargs))) numargs++;
                    code.add((id->index < MAXARGS ? CODE_CALLARG : CODE_CALL)|(numargs<<8)|(id->index<<13));
                    break;
                case ID_COMMAND:
                {
                    int comtype = CODE_COM, fakeargs = 0;
                    bool rep = false;
                    for(const char *fmt = id->args; *fmt; fmt++) switch(*fmt)
                    {
                    case 'S':
                    case 's':
                        if(more) more = compilearg(code, p, *fmt == 's' ? VAL_CSTR : VAL_STR, prevargs+numargs);
                        if(!more)
                        {
                            if(rep) break;
                            compilestr(code, NULL, 0, *fmt=='s');
                            fakeargs++;
                        }
                        else if(!fmt[1])
                        {
                            int numconc = 1;
                            while(numargs + numconc < MAXARGS && (more = compilearg(code, p, VAL_CSTR, prevargs+numargs+numconc))) numconc++;
                            if(numconc > 1) code.add(CODE_CONC|RET_STR|(numconc<<8));
                        }
                        numargs++;
                        break;
                    case 'i': if(more) more = compilearg(code, p, VAL_INT, prevargs+numargs); if(!more) { if(rep) break; compileint(code); fakeargs++; } numargs++; break;
                    case 'b': if(more) more = compilearg(code, p, VAL_INT, prevargs+numargs); if(!more) { if(rep) break; compileint(code, INT_MIN); fakeargs++; } numargs++; break;
                    case 'f': if(more) more = compilearg(code, p, VAL_FLOAT, prevargs+numargs); if(!more) { if(rep) break; compilefloat(code); fakeargs++; } numargs++; break;
                    case 'g': if(more) more = compilearg(code, p, VAL_FLOAT, prevargs+numargs); if(!more) { if(rep) break; compilefloat(code, -FLT_MAX); fakeargs++; } numargs++; break;
                    case 'F': if(more) more = compilearg(code, p, VAL_FLOAT, prevargs+numargs); if(!more) { if(rep) break; code.add(CODE_DUP|RET_FLOAT); fakeargs++; } numargs++; break;
                    case 'T':
                    case 't': if(more) more = compilearg(code, p, *fmt == 't' ? VAL_CANY : VAL_ANY, prevargs+numargs); if(!more) { if(rep) break; compilenull(code); fakeargs++; } numargs++; break;
                    case 'E': if(more) more = compilearg(code, p, VAL_COND, prevargs+numargs); if(!more) { if(rep) break; compilenull(code); fakeargs++; } numargs++; break;
                    case 'e': if(more) more = compilearg(code, p, VAL_CODE, prevargs+numargs); if(!more) { if(rep) break; compileblock(code); fakeargs++; } numargs++; break;
                    case 'r': if(more) more = compilearg(code, p, VAL_IDENT, prevargs+numargs); if(!more) { if(rep) break; compileident(code); fakeargs++; } numargs++; break;
                    case '$': compileident(code, id); numargs++; break;
                    case 'N': compileint(code, numargs-fakeargs); numargs++; break;
#ifndef STANDALONE
                    case 'D': comtype = CODE_COMD; numargs++; break;
#endif
                    case 'C': comtype = CODE_COMC; if(more) while(numargs < MAXARGS && (more = compilearg(code, p, VAL_CANY, prevargs+numargs))) numargs++; goto compilecomv;
                    case 'V': comtype = CODE_COMV; if(more) while(numargs < MAXARGS && (more = compilearg(code, p, VAL_CANY, prevargs+numargs))) numargs++; goto compilecomv;
                    case '1': case '2': case '3': case '4':
                        if(more && numargs < MAXARGS)
                        {
                            int numrep = *fmt-'0'+1;
                            fmt -= numrep;
                            rep = true;
                        }
                        else for(; numargs > MAXARGS; numargs--) code.add(CODE_POP);
                        break;
                    }
                    code.add(comtype|retcodeany(rettype)|(id->index<<8));
                    break;
                compilecomv:
                    code.add(comtype|retcodeany(rettype)|(numargs<<8)|(id->index<<13));
                    break;
                }
                case ID_LOCAL:
                    if(more) while(numargs < MAXARGS && (more = compilearg(code, p, VAL_LOCAL, prevargs+numargs))) numargs++;
                    if(more) while((more = compilearg(code, p, VAL_POP)));
                    code.add(CODE_LOCAL|(numargs<<8));
                    break;
                case ID_DO:
                    if(more) more = compilearg(code, p, VAL_CODE, prevargs);
                    code.add((more ? CODE_DO : CODE_NULL) | retcodeany(rettype));
                    break;
                case ID_DOARGS:
                    if(more) more = compilearg(code, p, VAL_CODE, prevargs);
                    code.add((more ? CODE_DOARGS : CODE_NULL) | retcodeany(rettype));
                    break;
                case ID_IF:
                    if(more) more = compilearg(code, p, VAL_CANY, prevargs);
                    if(!more) code.add(CODE_NULL | retcodeany(rettype));
                    else
                    {
                        int start1 = code.length();
                        more = compilearg(code, p, VAL_CODE, prevargs+1);
                        if(!more) { code.add(CODE_POP); code.add(CODE_NULL | retcodeany(rettype)); }
                        else
                        {
                            int start2 = code.length();
                            more = compilearg(code, p, VAL_CODE, prevargs+2);
                            uint inst1 = code[start1], op1 = inst1&~CODE_RET_MASK, len1 = start2 - (start1+1);
                            if(!more)
                            {
                                if(op1 == (CODE_BLOCK|(len1<<8)))
                                {
                                    code[start1] = (len1<<8) | CODE_JUMP_FALSE;
                                    code[start1+1] = CODE_ENTER_RESULT;
                                    code[start1+len1] = (code[start1+len1]&~CODE_RET_MASK) | retcodeany(rettype);
                                    break;
                                }
                                compileblock(code);
                            }
                            else
                            {
                                uint inst2 = code[start2], op2 = inst2&~CODE_RET_MASK, len2 = code.length() - (start2+1);
                                if(op2 == (CODE_BLOCK|(len2<<8)))
                                {
                                    if(op1 == (CODE_BLOCK|(len1<<8)))
                                    {
                                        code[start1] = ((start2-start1)<<8) | CODE_JUMP_FALSE;
                                        code[start1+1] = CODE_ENTER_RESULT;
                                        code[start1+len1] = (code[start1+len1]&~CODE_RET_MASK) | retcodeany(rettype);
                                        code[start2] = (len2<<8) | CODE_JUMP;
                                        code[start2+1] = CODE_ENTER_RESULT;
                                        code[start2+len2] = (code[start2+len2]&~CODE_RET_MASK) | retcodeany(rettype);
                                        break;
                                    }
                                    else if(op1 == (CODE_EMPTY|(len1<<8)))
                                    {
                                        code[start1] = CODE_NULL | (inst2&CODE_RET_MASK);
                                        code[start2] = (len2<<8) | CODE_JUMP_TRUE;
                                        code[start2+1] = CODE_ENTER_RESULT;
                                        code[start2+len2] = (code[start2+len2]&~CODE_RET_MASK) | retcodeany(rettype);
                                        break;
                                    }
                                }
                            }
                            code.add(CODE_COM|retcodeany(rettype)|(id->index<<8));
                        }
                    }
                    break;
                case ID_RESULT:
                    if(more) more = compilearg(code, p, VAL_ANY, prevargs);
                    code.add((more ? CODE_RESULT : CODE_NULL) | retcodeany(rettype));
                    break;
                case ID_NOT:
                    if(more) more = compilearg(code, p, VAL_CANY, prevargs);
                    code.add((more ? CODE_NOT : CODE_TRUE) | retcodeany(rettype));
                    break;
                case ID_AND:
                case ID_OR:
                    if(more) more = compilearg(code, p, VAL_COND, prevargs);
                    if(!more) { code.add((id->type == ID_AND ? CODE_TRUE : CODE_FALSE) | retcodeany(rettype)); }
                    else
                    {
                        numargs++;
                        int start = code.length(), end = start;
                        while(numargs < MAXARGS)
                        {
                            more = compilearg(code, p, VAL_COND, prevargs+numargs);
                            if(!more) break;
                            numargs++;
                            if((code[end]&~CODE_RET_MASK) != (CODE_BLOCK|(uint(code.length()-(end+1))<<8))) break;
                            end = code.length();
                        }
                        if(more)
                        {
                            while(numargs < MAXARGS && (more = compilearg(code, p, VAL_COND, prevargs+numargs))) numargs++;
                            code.add(CODE_COMV|retcodeany(rettype)|(numargs<<8)|(id->index<<13));
                        }
                        else
                        {
                            uint op = id->type == ID_AND ? CODE_JUMP_RESULT_FALSE : CODE_JUMP_RESULT_TRUE;
                            code.add(op);
                            end = code.length();
                            while(start+1 < end)
                            {
                                uint len = code[start]>>8;
                                code[start] = ((end-(start+1))<<8) | op;
                                code[start+1] = CODE_ENTER;
                                code[start+len] = (code[start+len]&~CODE_RET_MASK) | retcodeany(rettype);
                                start += len+1;
                            }
                        }
                    }
                    break;
                case ID_VAR:
                    if(!(more = compilearg(code, p, VAL_INT, prevargs))) code.add(CODE_PRINT|(id->index<<8));
                    else if(!(id->flags&IDF_HEX) || !(more = compilearg(code, p, VAL_INT, prevargs+1))) code.add(CODE_IVAR1|(id->index<<8));
                    else if(!(more = compilearg(code, p, VAL_INT, prevargs+2))) code.add(CODE_IVAR2|(id->index<<8));
                    else code.add(CODE_IVAR3|(id->index<<8));
                    break;
                case ID_FVAR:
                    if(!(more = compilearg(code, p, VAL_FLOAT, prevargs))) code.add(CODE_PRINT|(id->index<<8));
                    else code.add(CODE_FVAR1|(id->index<<8));
                    break;
                case ID_SVAR:
                    if(!(more = compilearg(code, p, VAL_CSTR, prevargs))) code.add(CODE_PRINT|(id->index<<8));
                    else
                    {
                        do ++numargs;
                        while(numargs < MAXARGS && (more = compilearg(code, p, VAL_CANY, prevargs+numargs)));
                        if(numargs > 1) code.add(CODE_CONC|RET_STR|(numargs<<8));
                        code.add(CODE_SVAR1|(id->index<<8));
                    }
                    break;
            }
        }
    endstatement:
        if(more) while(compilearg(code, p, VAL_POP));
        if(stmtrec >= 0) linerecs[stmtrec].end = code.length();
        p += strcspn(p, ")];/\n\0");
        int c = *p++;
        switch(c)
        {
            case '\0':
                if(c != brak) debugcodeline(line, "Missing \"%c\"", brak);
                p--;
                return;

            case ')':
            case ']':
                if(c == brak) return;
                debugcodeline(p-1, "Unexpected \"%c\"", c); // where the character is, not where its statements began
                break;

            case '/':
                if(*p == '/') p += strcspn(p, "\n\0");
                goto endstatement;
        }
    }
}

static void compilemain(vector<uint> &code, const char *p, int rettype = VAL_ANY);

// code built from strings at run time (blocks with @ substitutions, code held in variables) is usually the same text every time,
// so keep what it compiled to rather than compiling it again; map scripts compile some identifiers differently, so they get their own
static hashtable<const char *, uint *> compilecache[2];
static bool compilecacheflush = false;
VAR(0, compilecachesize, 0, 4096, VAR_MAX); // entries kept in each before it is flushed, 0 disables

static void clearcompilecache()
{
    loopi(2)
    {
        enumeratekt(compilecache[i], const char *, key, uint *, code, { freecode(code); delete[] (char *)key; });
        compilecache[i].clear();
    }
    compilecacheflush = false;
}

static uint *compilecached(const char *str)
{
    hashtable<const char *, uint *> &cache = compilecache[identflags&IDF_MAP ? 1 : 0];
    if(compilecachesize)
    {
        uint **found = cache.access(str);
        if(found)
        {
            CSPERFINC(cachehit);
            return *found;
        }
    }

    CSPERFINC(cachemiss);
    vector<uint> buf;
    buf.reserve(64);
    compilemain(buf, str);
    uint *code = buf.disown();
    if(!compilecachesize) return code;

    if(cache.numelems >= compilecachesize)
    { // running code may be using cached code, so only flush once nothing is running
        compilecacheflush = true;
        return code;
    }
    code[0] += 0x100; // the cache holds a reference, so arguments given the code never free it
    cache[newstring(str)] = code;
    return code;
}

static void compilemain(vector<uint> &code, const char *p, int rettype)
{
#ifdef CSPERF
    Uint64 starttime = SDL_GetPerformanceCounter();
    csperf.compiles++;
#endif
    int start = code.length(), firstrec = linerecs.length();
    code.add(CODE_START);
    compilestatements(code, p, VAL_ANY);
    code.add(CODE_EXIT|(rettype < VAL_ANY ? rettype<<CODE_RET : 0));
    if(linerecs.length() > firstrec)
    {
        int numrecs = 0;
        bool sorted = true;
        for(int i = firstrec; i < linerecs.length(); i++)
        {
            linerec &r = linerecs[i];
            if(r.end <= r.start || r.end > uint(code.length())) continue; // made no code, or dropped while compiling
            r.start -= start;
            r.end -= start;
            if(numrecs && r.start < linerecs[firstrec + numrecs - 1].start) sorted = false;
            linerecs[firstrec + numrecs++] = r;
        }
        linerecs.setsize(firstrec + numrecs);
        if(numrecs)
        {
            linerec *recs = &linerecs[firstrec];
            // by start, and the outer of two that start together first, which is the order they're made in
            if(!sorted) quicksort(recs, numrecs, [](const linerec &a, const linerec &b) { return a.start < b.start || (a.start == b.start && a.end > b.end); });
            code[start] |= CODE_LINES;
            code.add(LINETABLE_MAGIC);
            code.add(uint(compilesrc ? compilesrc->src : -1));
            code.add(uint(numrecs));
            code.put((const uint *)recs, numrecs*3);
        }
        linerecs.setsize(firstrec);
    }
#ifdef CSPERF
    csperf.compileticks += SDL_GetPerformanceCounter() - starttime;
#endif
}

// code a file defines (an alias body, a UI) keeps the file and line it was defined at, counting its lines from there
static uint *compilecodeat(const char *p, int src, int line)
{
    compilesource cs = { p, p + strlen(p), p, src, line, line }, *oldsrc = compilesrc;
    if(line > 0) compilesrc = &cs;
    vector<uint> buf;
    buf.reserve(64);
    compilemain(buf, p);
    compilesrc = oldsrc;
    uint *code = new uint[buf.length()];
    memcpy(code, buf.getbuf(), buf.length()*sizeof(uint));
    code[0] += 0x100;
    return code;
}

uint *compilecode(const char *p)
{
    int src = -1, line = 0;
    if(!definedat(p, src, line)) line = 0;
    return compilecodeat(p, src, line);
}

static inline const uint *forcecode(tagval &v)
{
    if(v.type != VAL_CODE)
    {
        CSPERFINC(forcecode);
        vector<uint> buf;
        buf.reserve(64);
        compilemain(buf, v.getstr());
        freearg(v);
        v.setcode(buf.disown()+1);
    }
    return v.code;
}

static inline void forcecond(tagval &v)
{
    switch(v.type)
    {
        case VAL_STR: case VAL_MACRO: case VAL_CSTR:
            if(v.s[0]) forcecode(v);
            else v.setint(0);
            break;
    }
}

void keepcode(uint *code)
{
    if(!code) return;
    switch(*code&CODE_OP_MASK)
    {
        case CODE_START:
            *code += 0x100;
            return;
    }
    switch(code[-1]&CODE_OP_MASK)
    {
        case CODE_START:
            code[-1] += 0x100;
            break;
        case CODE_OFFSET:
            code -= int(code[-1]>>8);
            *code += 0x100;
            break;
    }
}

void freecode(uint *code)
{
    if(!code) return;
    switch(*code&CODE_OP_MASK)
    {
        case CODE_START:
            *code -= 0x100;
            if(int(*code) < 0x100) delete[] code;
            return;
    }
    switch(code[-1]&CODE_OP_MASK)
    {
        case CODE_START:
            code[-1] -= 0x100;
            if(int(code[-1]) < 0x100) delete[] &code[-1];
            break;
        case CODE_OFFSET:
            code -= int(code[-1]>>8);
            *code -= 0x100;
            if(int(*code) < 0x100) delete[] code;
            break;
    }
}

void printvar(ident *id, int n, const char *str)
{
    string output;
    if(n >= 0 && id->flags&IDF_HEX && id->maxval == 0xFFFFFF)
        formatstring(output, "%s = 0x%.6X (%d, %d, %d)", id->name, n, (n>>16)&0xFF, (n>>8)&0xFF, n&0xFF);
    else if(id->flags&IDF_HEX && uint(id->maxval) == 0xFFFFFFFFU)
        formatstring(output, "%s = 0x%.8X (%d, %d, %d, %d)", id->name, n, n>>24, (n>>16)&0xFF, (n>>8)&0xFF, n&0xFF);
    else formatstring(output, n >= 0 && id->flags&IDF_HEX ? "%s = 0x%X" : "%s = %d", id->name, n);
    if(str && *str) concformatstring(output, " (%s)", str);
    conoutf(colourwhite, "%s", output);
}
void printintvar(ident *id, int n, const char *str) { printvar(id, n, str); }

void printfvar(ident *id, float f, const char *str)
{
    defformatstring(output, "%s = %s", id->name, floatstr(f));
    if(str && *str) concformatstring(output, " (%s)", str);
    conoutf(colourwhite, "%s", output);
}
void printfloatvar(ident *id, float f, const char *str) { printfvar(id, f, str); }

void printsvar(ident *id, const char *s, const char *str)
{
    defformatstring(output, strchr(s, '"') ? "%s = [%s]" : "%s = \"%s\"", id->name, s);
    if(str && *str) concformatstring(output, " (%s)", str);
    conoutf(colourwhite, "%s", output);
}

void printsvar(ident *id, const vec &v, const char *str)
{
    defformatstring(output, "%s %s %s", floatstr(v.x), floatstr(v.y), floatstr(v.z));
    if(str && *str) concformatstring(output, " (%s)", str);
    conoutf(colourwhite, "%s", output);
}

template <class V>
static void printvar(ident *id, int type, V &val)
{
    switch(type)
    {
        case VAL_INT: printvar(id, val.getint()); break;
        case VAL_FLOAT: printfvar(id, val.getfloat()); break;
        default: printsvar(id, val.getstr()); break;
    }
}

void printvar(ident *id)
{
    switch(id->type)
    {
        case ID_VAR: printvar(id, *id->storage.i); break;
        case ID_FVAR: printfvar(id, *id->storage.f); break;
        case ID_SVAR: printsvar(id, *id->storage.s); break;
        case ID_ALIAS: printvar(id, id->valtype, *id); break;
        case ID_COMMAND:
            if(id->flags&IDF_EMUVAR)
            {
                tagval result;
                executeret(id, NULL, 0, true, result);
                printvar(id, result.type, result);
                freearg(result);
            }
            break;
    }
}
ICOMMAND(IDF_SAFE, printvar, "r", (ident *id), printvar(id));

typedef void (__cdecl *comfun)();
typedef void (__cdecl *comfun1)(void *);
typedef void (__cdecl *comfun2)(void *, void *);
typedef void (__cdecl *comfun3)(void *, void *, void *);
typedef void (__cdecl *comfun4)(void *, void *, void *, void *);
typedef void (__cdecl *comfun5)(void *, void *, void *, void *, void *);
typedef void (__cdecl *comfun6)(void *, void *, void *, void *, void *, void *);
typedef void (__cdecl *comfun7)(void *, void *, void *, void *, void *, void *, void *);
typedef void (__cdecl *comfun8)(void *, void *, void *, void *, void *, void *, void *, void *);
typedef void (__cdecl *comfun9)(void *, void *, void *, void *, void *, void *, void *, void *, void *);
typedef void (__cdecl *comfun10)(void *, void *, void *, void *, void *, void *, void *, void *, void *, void *);
typedef void (__cdecl *comfun11)(void *, void *, void *, void *, void *, void *, void *, void *, void *, void *, void *);
typedef void (__cdecl *comfun12)(void *, void *, void *, void *, void *, void *, void *, void *, void *, void *, void *, void *);
typedef void (__cdecl *comfun13)(void *, void *, void *, void *, void *, void *, void *, void *, void *, void *, void *, void *, void *);
typedef void (__cdecl *comfun14)(void *, void *, void *, void *, void *, void *, void *, void *, void *, void *, void *, void *, void *, void *);
typedef void (__cdecl *comfun15)(void *, void *, void *, void *, void *, void *, void *, void *, void *, void *, void *, void *, void *, void *, void *);
typedef void (__cdecl *comfun16)(void *, void *, void *, void *, void *, void *, void *, void *, void *, void *, void *, void *, void *, void *, void *, void *);
typedef void (__cdecl *comfunv)(tagval *, int);

static const uint *skipcode(const uint *code, tagval &result = noret)
{
    int depth = 0;
    for(;;)
    {
        uint op = *code++;
        switch(op&0xFF)
        {
            case CODE_MACRO:
            case CODE_VAL|RET_STR:
            {
                uint len = op>>8;
                code += len/sizeof(uint) + 1;
                continue;
            }
            case CODE_VAL|RET_INT:
            case CODE_VAL|RET_FLOAT:
                code++; // the value follows
                continue;
            case CODE_BLOCK:
            case CODE_JUMP:
            case CODE_JUMP_TRUE:
            case CODE_JUMP_FALSE:
            case CODE_JUMP_RESULT_TRUE:
            case CODE_JUMP_RESULT_FALSE:
            {
                uint len = op>>8;
                code += len;
                continue;
            }
            case CODE_ENTER:
            case CODE_ENTER_RESULT:
                ++depth;
                continue;
            case CODE_EXIT|RET_NULL: case CODE_EXIT|RET_STR: case CODE_EXIT|RET_INT: case CODE_EXIT|RET_FLOAT:
                if(depth <= 0)
                {
                    if(&result != &noret) forcearg(result, op&CODE_RET_MASK);
                    return code;
                }
                --depth;
                continue;
        }
    }
}

#ifndef STANDALONE
static inline uint *copycode(const uint *src)
{
    const uint *end = skipcode(src);
    size_t len = end - src;
    uint *dst = new uint[len + 1];
    dst[0] = CODE_START;
    memcpy(&dst[1], src, len*sizeof(uint));
    // blocks inside find the start of their code by their offset, which has to count from the copy's start now
    for(size_t i = 1; i <= len; i++)
    {
        uint op = dst[i];
        switch(op&0xFF)
        {
            case CODE_MACRO: case CODE_VAL|RET_STR: i += (op>>8)/sizeof(uint) + 1; break;
            case CODE_VAL|RET_INT: case CODE_VAL|RET_FLOAT: i++; break;
            case CODE_OFFSET: dst[i] = CODE_OFFSET|uint((i+1)<<8); break;
        }
    }
    return dst+1;
}

static inline void copyarg(tagval &dst, const tagval &src)
{
    switch(src.type)
    {
        case VAL_INT:
        case VAL_FLOAT:
        case VAL_IDENT: case VAL_LOCAL:
            dst = src;
            break;
        case VAL_STR:
        case VAL_MACRO:
        case VAL_CSTR:
            dst.setstr(newstring(src.s));
            break;
        case VAL_CODE:
            dst.setcode(copycode(src.code));
            break;
        default:
            dst.setnull();
            break;
    }
}

static inline void addreleaseaction(ident *id, tagval *args, int numargs)
{
    tagval *dst = addreleaseaction(id, numargs+1);
    if(dst) { args[numargs].setint(1); loopi(numargs+1) copyarg(dst[i], args[i]); }
    else args[numargs].setint(0);
}
#endif

static inline void callcommand(ident *id, tagval *args, int numargs, bool lookup = false)
{
    if(SANDBOXED(id, IDF_SAFE))
    {
        sandboxdeny(id->name, "call");
        loopi(numargs) freearg(args[i]);
        return;
    }
    CSPERFINC(callcmd);
    int i = -1, fakeargs = 0;
    bool rep = false;
    for(const char *fmt = id->args; *fmt; fmt++) switch(*fmt)
    {
        case 'i': if(++i >= numargs) { if(rep) break; args[i].setint(0); fakeargs++; } else forceint(args[i]); break;
        case 'b': if(++i >= numargs) { if(rep) break; args[i].setint(INT_MIN); fakeargs++; } else forceint(args[i]); break;
        case 'f': if(++i >= numargs) { if(rep) break; args[i].setfloat(0.0f); fakeargs++; } else forcefloat(args[i]); break;
        case 'g': if(++i >= numargs) { if(rep) break; args[i].setfloat(-FLT_MAX); fakeargs++; } else forcefloat(args[i]); break;
        case 'F': if(++i >= numargs) { if(rep) break; args[i].setfloat(args[i-1].getfloat()); fakeargs++; } else forcefloat(args[i]); break;
        case 'S': if(++i >= numargs) { if(rep) break; args[i].setstr(newstring("")); fakeargs++; } else forcestr(args[i]); break;
        case 's': if(++i >= numargs) { if(rep) break; args[i].setcstr(""); fakeargs++; } else forcestr(args[i]); break;
        case 'T':
        case 't': if(++i >= numargs) { if(rep) break; args[i].setnull(); fakeargs++; } break;
        case 'E': if(++i >= numargs) { if(rep) break; args[i].setnull(); fakeargs++; } else forcecond(args[i]); break;
        case 'e':
            if(++i >= numargs)
            {
                if(rep) break;
                args[i].setcode(emptyblock[VAL_NULL]+1);
                fakeargs++;
            }
            else forcecode(args[i]);
            break;
        case 'r': if(++i >= numargs) { if(rep) break; args[i].setident(dummyident); fakeargs++; } else forceident(args[i]); break;
        case '$': if(++i < numargs) freearg(args[i]); args[i].setident(id); break;
        case 'N': if(++i < numargs) freearg(args[i]); args[i].setint(lookup ? -1 : i-fakeargs); break;
#ifndef STANDALONE
        case 'D': if(++i < numargs) freearg(args[i]); addreleaseaction(id, args, i); fakeargs++; break;
#endif
        case 'C': { i = max(i+1, numargs); vector<char> buf; ((comfun1)id->fun)(conc(buf, args, i, true)); goto cleanup; }
        case 'V': i = max(i+1, numargs); ((comfunv)id->fun)(args, i); goto cleanup;
        case '1': case '2': case '3': case '4': if(i+1 < numargs) { fmt -= *fmt-'0'+1; rep = true; } break;
    }
    ++i;
    #define OFFSETARG(n) n
    #define ARG(n) (id->argmask&(1<<(n)) ? (void *)args[OFFSETARG(n)].s : (void *)&args[OFFSETARG(n)].i)
    #define CALLCOM(n) \
        switch(n) \
        { \
            case 0: ((comfun)id->fun)(); break; \
            case 1: ((comfun1)id->fun)(ARG(0)); break; \
            case 2: ((comfun2)id->fun)(ARG(0), ARG(1)); break; \
            case 3: ((comfun3)id->fun)(ARG(0), ARG(1), ARG(2)); break; \
            case 4: ((comfun4)id->fun)(ARG(0), ARG(1), ARG(2), ARG(3)); break; \
            case 5: ((comfun5)id->fun)(ARG(0), ARG(1), ARG(2), ARG(3), ARG(4)); break; \
            case 6: ((comfun6)id->fun)(ARG(0), ARG(1), ARG(2), ARG(3), ARG(4), ARG(5)); break; \
            case 7: ((comfun7)id->fun)(ARG(0), ARG(1), ARG(2), ARG(3), ARG(4), ARG(5), ARG(6)); break; \
            case 8: ((comfun8)id->fun)(ARG(0), ARG(1), ARG(2), ARG(3), ARG(4), ARG(5), ARG(6), ARG(7)); break; \
            case 9: ((comfun9)id->fun)(ARG(0), ARG(1), ARG(2), ARG(3), ARG(4), ARG(5), ARG(6), ARG(7), ARG(8)); break; \
            case 10: ((comfun10)id->fun)(ARG(0), ARG(1), ARG(2), ARG(3), ARG(4), ARG(5), ARG(6), ARG(7), ARG(8), ARG(9)); break; \
            case 11: ((comfun11)id->fun)(ARG(0), ARG(1), ARG(2), ARG(3), ARG(4), ARG(5), ARG(6), ARG(7), ARG(8), ARG(9), ARG(10)); break; \
            case 12: ((comfun12)id->fun)(ARG(0), ARG(1), ARG(2), ARG(3), ARG(4), ARG(5), ARG(6), ARG(7), ARG(8), ARG(9), ARG(10), ARG(11)); break; \
            case 13: ((comfun13)id->fun)(ARG(0), ARG(1), ARG(2), ARG(3), ARG(4), ARG(5), ARG(6), ARG(7), ARG(8), ARG(9), ARG(10), ARG(11), ARG(12)); break; \
            case 14: ((comfun14)id->fun)(ARG(0), ARG(1), ARG(2), ARG(3), ARG(4), ARG(5), ARG(6), ARG(7), ARG(8), ARG(9), ARG(10), ARG(11), ARG(12), ARG(13)); break; \
            case 15: ((comfun15)id->fun)(ARG(0), ARG(1), ARG(2), ARG(3), ARG(4), ARG(5), ARG(6), ARG(7), ARG(8), ARG(9), ARG(10), ARG(11), ARG(12), ARG(13), ARG(14)); break; \
            case 16: ((comfun16)id->fun)(ARG(0), ARG(1), ARG(2), ARG(3), ARG(4), ARG(5), ARG(6), ARG(7), ARG(8), ARG(9), ARG(10), ARG(11), ARG(12), ARG(13), ARG(14), ARG(15)); break; \
        }
    CALLCOM(i)
    #undef OFFSETARG
cleanup:
    loopk(i) freearg(args[k]);
    for(; i < numargs; i++) freearg(args[i]);
}

#define MAXRUNDEPTH 255

// an error a command prints itself while script runs gets the trace too
bool scriptconsoleerror(const char *msg)
{
    if(scripterrs.printing || !rundepth || nodebug) return false;
    scripterror(msg, true);
    return true;
}

// a warning that script can cause, in any colour, gets the trace like an error when script is running
void scriptconoutf(int color, const char *s, ...)
{
    defvformatbigstring(msg, s, s);
    if(scripterrs.printing || !rundepth || nodebug) conoutf(color, "%s", msg);
    else scripterror(msg, true, color);
}

// where the file being loaded defines something given as str, for things that keep their definition to report later;
// with from, something made inside an alias the file calls gets the nearest line known and the file's statement that called
bool scriptdefinedat(const char *str, int &src, int &line, int *fromsrc, int *fromline)
{
    if(fromline) *fromline = 0;
    if(definedat(str, src, line)) return true;
    if(!fromline || !curload || !curload->table || !runposition(src, line)) return false;
    for(const runframe *f = curframe; f; f = f->prev) if(framechunk(f) == curload->chunk)
    {
        *fromline = findline(curload->table, uint(f->pc - 1 - curload->chunk));
        *fromsrc = int(curload->table[1]);
        break;
    }
    return true;
}
const char *scriptsourcename(int src) { return scriptsources.inrange(src) ? scriptsources[src] : NULL; }

uintptr_t runcodestack_max;
VAR(0, debugruncodestack, 0, 0, 1);
VARR(runcodestack, 0);

// runcode comes in two copies: with LINES each frame notes the statement it reached, so errors can name their line,
// and without it running code does none of that work; dbgscriptlines picks the copy wherever script starts running
VAR(0, dbgscriptlines, 0, 0, 1);
#define SETPC if(LINES) frame.pc = code

template<bool LINES> static const uint *runcodeas(const uint *code, tagval &result)
{
    result.setnull();
    if(rundepth >= MAXRUNDEPTH)
    {
        debugcode("Exceeded recursion limit");
        return skipcode(code, result);
    }
    int numargs = 0;

    if(debugruncodestack && !rundepth) runcodestack_max = (uintptr_t)&numargs;
    if(!rundepth && !sandboxsteps.scoped)
    {
        sandboxsteps.used = 0;
        sandboxsteps.spent = false;
    }

#ifdef CSPERF
    Uint64 starttime = rundepth ? 0 : SDL_GetPerformanceCounter();
#endif
    ++rundepth;
    tagval args[MAXARGS+MAXRESULTS], *prevret = commandret;
    commandret = &result;
    runframe frame = { code, code, curframe };
    if(LINES) curframe = &frame;
    for(;;)
    {
        uint op = *code++;
        if((identflags&(IDF_MAP|IDF_LIFTED)) == IDF_MAP && ++sandboxsteps.used > sandboxsteps.limit) goto spent;
#ifdef CSPERF
        csperf.ops++;
        csperf.ophist[op&0xFF]++;
#endif
        switch(op&0xFF)
        {
            case CODE_START: case CODE_START|CODE_LINES: case CODE_OFFSET: continue;

            #define RETOP(op, val) \
                case op: \
                    freearg(result); \
                    val; \
                    continue;

            RETOP(CODE_NULL|RET_NULL, result.setnull())
            RETOP(CODE_NULL|RET_STR, result.setstr(newstring("")))
            RETOP(CODE_NULL|RET_INT, result.setint(0))
            RETOP(CODE_NULL|RET_FLOAT, result.setfloat(0.0f))

            RETOP(CODE_FALSE|RET_STR, result.setstr(newstring("0")))
            case CODE_FALSE|RET_NULL:
            RETOP(CODE_FALSE|RET_INT, result.setint(0))
            RETOP(CODE_FALSE|RET_FLOAT, result.setfloat(0.0f))

            RETOP(CODE_TRUE|RET_STR, result.setstr(newstring("1")))
            case CODE_TRUE|RET_NULL:
            RETOP(CODE_TRUE|RET_INT, result.setint(1))
            RETOP(CODE_TRUE|RET_FLOAT, result.setfloat(1.0f))

            #define RETPOP(op, val) \
                RETOP(op, { --numargs; val; freearg(args[numargs]); })

            RETPOP(CODE_NOT|RET_STR, result.setstr(newstring(getbool(args[numargs]) ? "0" : "1")))
            case CODE_NOT|RET_NULL:
            RETPOP(CODE_NOT|RET_INT, result.setint(getbool(args[numargs]) ? 0 : 1))
            RETPOP(CODE_NOT|RET_FLOAT, result.setfloat(getbool(args[numargs]) ? 0.0f : 1.0f))

            case CODE_POP:
                freearg(args[--numargs]);
                continue;
            case CODE_ENTER:
                code = runcodeas<LINES>(code, args[numargs++]);
                continue;
            case CODE_ENTER_RESULT:
                freearg(result);
                code = runcodeas<LINES>(code, result);
                continue;
            case CODE_EXIT|RET_STR: case CODE_EXIT|RET_INT: case CODE_EXIT|RET_FLOAT:
                forcearg(result, op&CODE_RET_MASK);
                // fall-through
            case CODE_EXIT|RET_NULL:
                goto exit;
            case CODE_RESULT_ARG|RET_STR: case CODE_RESULT_ARG|RET_INT: case CODE_RESULT_ARG|RET_FLOAT:
                forcearg(result, op&CODE_RET_MASK);
                // fall-through
            case CODE_RESULT_ARG|RET_NULL:
                args[numargs++] = result;
                result.setnull();
                continue;
            case CODE_PRINT:
                printvar(identmap[op>>8]);
                continue;
            case CODE_LOCAL:
            {
                freearg(result);
                int numlocals = op>>8, offset = numargs-numlocals;
                identstack locals[MAXARGS];
                loopi(numlocals) pushalias(*args[offset+i].id, locals[i]);
                code = runcodeas<LINES>(code, result);
                for(int i = offset; i < numargs; i++) popalias(*args[i].id);
                goto exit;
            }

            case CODE_DOARGS|RET_NULL: case CODE_DOARGS|RET_STR: case CODE_DOARGS|RET_INT: case CODE_DOARGS|RET_FLOAT:
            {
                UNDOARGS
                freearg(result);
                runcodeas<LINES>(args[--numargs].code, result);
                freearg(args[numargs]);
                forcearg(result, op&CODE_RET_MASK);
                REDOARGS
                continue;
            }

            case CODE_DO|RET_NULL: case CODE_DO|RET_STR: case CODE_DO|RET_INT: case CODE_DO|RET_FLOAT:
                freearg(result);
                runcodeas<LINES>(args[--numargs].code, result);
                freearg(args[numargs]);
                forcearg(result, op&CODE_RET_MASK);
                continue;

            case CODE_JUMP:
            {
                uint len = op>>8;
                code += len;
                continue;
            }
            case CODE_JUMP_TRUE:
            {
                uint len = op>>8;
                if(getbool(args[--numargs])) code += len;
                freearg(args[numargs]);
                continue;
            }
            case CODE_JUMP_FALSE:
            {
                uint len = op>>8;
                if(!getbool(args[--numargs])) code += len;
                freearg(args[numargs]);
                continue;
            }
            case CODE_JUMP_RESULT_TRUE:
            {
                uint len = op>>8;
                freearg(result);
                --numargs;
                if(args[numargs].type == VAL_CODE) { runcodeas<LINES>(args[numargs].code, result); freearg(args[numargs]); }
                else result = args[numargs];
                if(getbool(result)) code += len;
                continue;
            }
            case CODE_JUMP_RESULT_FALSE:
            {
                uint len = op>>8;
                freearg(result);
                --numargs;
                if(args[numargs].type == VAL_CODE) { runcodeas<LINES>(args[numargs].code, result); freearg(args[numargs]); }
                else result = args[numargs];
                if(!getbool(result)) code += len;
                continue;
            }

            case CODE_MACRO:
            {
                uint len = op>>8;
                args[numargs++].setmacro(code);
                code += len/sizeof(uint) + 1;
                continue;
            }

            case CODE_VAL|RET_STR:
            {
                uint len = op>>8;
                args[numargs++].setstr(newstring((const char *)code, len));
                code += len/sizeof(uint) + 1;
                continue;
            }
            case CODE_VALI|RET_STR:
            {
                char s[4] = { char((op>>8)&0xFF), char((op>>16)&0xFF), char((op>>24)&0xFF), '\0' };
                args[numargs++].setstr(newstring(s));
                continue;
            }
            case CODE_VAL|RET_NULL:
            case CODE_VALI|RET_NULL: args[numargs++].setnull(); continue;
            case CODE_VAL|RET_INT: args[numargs++].setint(int(*code++)); continue;
            case CODE_VALI|RET_INT: args[numargs++].setint(int(op)>>8); continue;
            case CODE_VAL|RET_FLOAT: args[numargs++].setfloat(*(const float *)code++); continue;
            case CODE_VALI|RET_FLOAT: args[numargs++].setfloat(float(int(op)>>8)); continue;

            case CODE_DUP|RET_NULL: args[numargs-1].getval(args[numargs]); numargs++; continue;
            case CODE_DUP|RET_INT: args[numargs].setint(args[numargs-1].getint()); numargs++; continue;
            case CODE_DUP|RET_FLOAT: args[numargs].setfloat(args[numargs-1].getfloat()); numargs++; continue;
            case CODE_DUP|RET_STR: args[numargs].setstr(newstring(args[numargs-1].getstr())); numargs++; continue;

            case CODE_FORCE|RET_STR: forcestr(args[numargs-1]); continue;
            case CODE_FORCE|RET_INT: forceint(args[numargs-1]); continue;
            case CODE_FORCE|RET_FLOAT: forcefloat(args[numargs-1]); continue;

            case CODE_RESULT|RET_NULL:
                freearg(result);
                result = args[--numargs];
                continue;
            case CODE_RESULT|RET_STR: case CODE_RESULT|RET_INT: case CODE_RESULT|RET_FLOAT:
                freearg(result);
                result = args[--numargs];
                forcearg(result, op&CODE_RET_MASK);
                continue;

            case CODE_EMPTY|RET_NULL: args[numargs++].setcode(emptyblock[VAL_NULL]+1); break;
            case CODE_EMPTY|RET_STR: args[numargs++].setcode(emptyblock[VAL_STR]+1); break;
            case CODE_EMPTY|RET_INT: args[numargs++].setcode(emptyblock[VAL_INT]+1); break;
            case CODE_EMPTY|RET_FLOAT: args[numargs++].setcode(emptyblock[VAL_FLOAT]+1); break;
            case CODE_BLOCK:
            {
                uint len = op>>8;
                args[numargs++].setcode(code+1);
                code += len;
                continue;
            }
            case CODE_COMPILE:
            {
                tagval &arg = args[numargs-1];
                switch(arg.type)
                {
                    case VAL_STR: case VAL_MACRO: case VAL_CSTR:
                    {
                        uint *cached = compilecached(arg.s);
                        freearg(arg);
                        arg.setcode(cached+1);
                        continue;
                    }
                }
                vector<uint> buf;
                buf.reserve(8);
                buf.add(CODE_START);
                switch(arg.type)
                {
                    case VAL_INT: compileint(buf, arg.i); break;
                    case VAL_FLOAT: compilefloat(buf, arg.f); break;
                    default: compilenull(buf); break;
                }
                buf.add(CODE_RESULT);
                buf.add(CODE_EXIT);
                arg.setcode(buf.disown()+1);
                continue;
            }
            case CODE_COND:
            {
                tagval &arg = args[numargs-1];
                switch(arg.type)
                {
                    case VAL_STR: case VAL_MACRO: case VAL_CSTR:
                        if(arg.s[0])
                        {
                            uint *cached = compilecached(arg.s);
                            freearg(arg);
                            arg.setcode(cached+1);
                        }
                        else forcenull(arg);
                        break;
                }
                continue;
            }

            case CODE_IDENT:
                args[numargs++].setident(identmap[op>>8]);
                continue;
            case CODE_IDENTARG:
            {
                ident *id = identmap[op>>8];
                if(!(aliasstack->usedargs&(1<<id->index)))
                {
                    pusharg(*id, nullval, aliasstack->argstack[id->index]);
                    aliasstack->usedargs |= 1<<id->index;
                }
                args[numargs++].setident(id);
                continue;
            }
            case CODE_IDENTU:
            {
                tagval &arg = args[numargs-1];
                ident *id = arg.type == VAL_STR || arg.type == VAL_MACRO || arg.type == VAL_CSTR ? newident(arg.s, IDF_UNKNOWN) : dummyident;
                if(id->index < MAXARGS && !(aliasstack->usedargs&(1<<id->index)))
                {
                    pusharg(*id, nullval, aliasstack->argstack[id->index]);
                    aliasstack->usedargs |= 1<<id->index;
                }
                freearg(arg);
                arg.setident(id);
                continue;
            }

            case CODE_LOOKUPU|RET_STR:
                #define LOOKUPU(aval, sval, ival, fval, nval) { \
                    tagval &arg = args[numargs-1]; \
                    if(arg.type != VAL_STR && arg.type != VAL_MACRO && arg.type != VAL_CSTR) continue; \
                    CSPERFINC(strlookup); \
                    ident *id = idents.access(arg.s); \
                    if(id) \
                    { \
                        int oldconvars = consolevars; \
                        if(consolevars == 1 && consolerun && id->flags&IDF_NOECHO) consolevars = 0; \
                        switch(id->type) \
                        { \
                            case ID_ALIAS: \
                                if(id->flags&IDF_UNKNOWN) break; \
                                freearg(arg); \
                                if(id->index < MAXARGS && !(aliasstack->usedargs&(1<<id->index))) { nval; consolevars = oldconvars; continue; } \
                                aval; \
                                continue; \
                            case ID_SVAR: freearg(arg); sval; consolevars = oldconvars; continue; \
                            case ID_VAR: freearg(arg); ival; consolevars = oldconvars; continue; \
                            case ID_FVAR: freearg(arg); fval; consolevars = oldconvars; continue; \
                            case ID_COMMAND: \
                            { \
                                freearg(arg); \
                                arg.setnull(); \
                                commandret = &arg; \
                                tagval buf[MAXARGS]; \
                                callcommand(id, buf, 0, true); \
                                forcearg(arg, op&CODE_RET_MASK); \
                                commandret = &result; \
                                consolevars = oldconvars; \
                                continue; \
                            } \
                            default: freearg(arg); nval; consolevars = oldconvars; continue; \
                        } \
                        consolevars = oldconvars; \
                    } \
                    SETPC; \
                    debugcode("Unknown alias lookup: %s", arg.s); \
                    freearg(arg); \
                    nval; \
                    continue; \
                }
                LOOKUPU(arg.setstr(newstring(id->getstr())),
                        arg.setstr(newstring(*id->storage.s)),
                        arg.setstr(newstring(intstr(*id->storage.i))),
                        arg.setstr(newstring(floatstr(*id->storage.f))),
                        arg.setstr(newstring("")));
            case CODE_LOOKUP|RET_STR:
                #define LOOKUP(aval) { \
                    ident *id = identmap[op>>8]; \
                    if(id->flags&IDF_UNKNOWN) { SETPC; debugcode("Unknown alias lookup: %s", id->name); } \
                    aval; \
                    continue; \
                }
                LOOKUP(args[numargs++].setstr(newstring(id->getstr())));
            case CODE_LOOKUPARG|RET_STR:
                #define LOOKUPARG(aval, nval) { \
                    ident *id = identmap[op>>8]; \
                    if(!(aliasstack->usedargs&(1<<id->index))) { nval; continue; } \
                    aval; \
                    continue; \
                }
                LOOKUPARG(args[numargs++].setstr(newstring(id->getstr())), args[numargs++].setstr(newstring("")));
            case CODE_LOOKUPU|RET_INT:
                LOOKUPU(arg.setint(id->getint()),
                        arg.setint(parseint(*id->storage.s)),
                        arg.setint(*id->storage.i),
                        arg.setint(int(*id->storage.f)),
                        arg.setint(0));
            case CODE_LOOKUP|RET_INT:
                LOOKUP(args[numargs++].setint(id->getint()));
            case CODE_LOOKUPARG|RET_INT:
                LOOKUPARG(args[numargs++].setint(id->getint()), args[numargs++].setint(0));
            case CODE_LOOKUPU|RET_FLOAT:
                LOOKUPU(arg.setfloat(id->getfloat()),
                        arg.setfloat(parsefloat(*id->storage.s)),
                        arg.setfloat(float(*id->storage.i)),
                        arg.setfloat(*id->storage.f),
                        arg.setfloat(0.0f));
            case CODE_LOOKUP|RET_FLOAT:
                LOOKUP(args[numargs++].setfloat(id->getfloat()));
            case CODE_LOOKUPARG|RET_FLOAT:
                LOOKUPARG(args[numargs++].setfloat(id->getfloat()), args[numargs++].setfloat(0.0f));
            case CODE_LOOKUPU|RET_NULL:
                LOOKUPU(id->getval(arg),
                        arg.setstr(newstring(*id->storage.s)),
                        arg.setint(*id->storage.i),
                        arg.setfloat(*id->storage.f),
                        arg.setnull());
            case CODE_LOOKUP|RET_NULL:
                LOOKUP(id->getval(args[numargs++]));
            case CODE_LOOKUPARG|RET_NULL:
                LOOKUPARG(id->getval(args[numargs++]), args[numargs++].setnull());

            case CODE_LOOKUPMU|RET_STR:
                LOOKUPU(id->getcstr(arg),
                        arg.setcstr(*id->storage.s),
                        arg.setstr(newstring(intstr(*id->storage.i))),
                        arg.setstr(newstring(floatstr(*id->storage.f))),
                        arg.setcstr(""));
            case CODE_LOOKUPM|RET_STR:
                LOOKUP(id->getcstr(args[numargs++]));
            case CODE_LOOKUPMARG|RET_STR:
                LOOKUPARG(id->getcstr(args[numargs++]), args[numargs++].setcstr(""));
            case CODE_LOOKUPMU|RET_NULL:
                LOOKUPU(id->getcval(arg),
                        arg.setcstr(*id->storage.s),
                        arg.setint(*id->storage.i),
                        arg.setfloat(*id->storage.f),
                        arg.setnull());
            case CODE_LOOKUPM|RET_NULL:
                LOOKUP(id->getcval(args[numargs++]));
            case CODE_LOOKUPMARG|RET_NULL:
                LOOKUPARG(id->getcval(args[numargs++]), args[numargs++].setnull());

            case CODE_SVAR|RET_STR: case CODE_SVAR|RET_NULL: args[numargs++].setstr(newstring(*identmap[op>>8]->storage.s)); continue;
            case CODE_SVAR|RET_INT: args[numargs++].setint(parseint(*identmap[op>>8]->storage.s)); continue;
            case CODE_SVAR|RET_FLOAT: args[numargs++].setfloat(parsefloat(*identmap[op>>8]->storage.s)); continue;
            case CODE_SVARM: args[numargs++].setcstr(*identmap[op>>8]->storage.s); continue;
            case CODE_SVAR1: SETPC; setsvarchecked(identmap[op>>8], args[--numargs].s); freearg(args[numargs]); continue;

            case CODE_IVAR|RET_INT: case CODE_IVAR|RET_NULL: args[numargs++].setint(*identmap[op>>8]->storage.i); continue;
            case CODE_IVAR|RET_STR: args[numargs++].setstr(newstring(intstr(*identmap[op>>8]->storage.i))); continue;
            case CODE_IVAR|RET_FLOAT: args[numargs++].setfloat(float(*identmap[op>>8]->storage.i)); continue;
            case CODE_IVAR1: SETPC; setvarchecked(identmap[op>>8], args[--numargs].i); continue;
            case CODE_IVAR2: SETPC; numargs -= 2; setvarchecked(identmap[op>>8], (args[numargs].i<<16)|(args[numargs+1].i<<8)); continue;
            case CODE_IVAR3: SETPC; numargs -= 3; setvarchecked(identmap[op>>8], (args[numargs].i<<16)|(args[numargs+1].i<<8)|args[numargs+2].i); continue;

            case CODE_FVAR|RET_FLOAT: case CODE_FVAR|RET_NULL: args[numargs++].setfloat(*identmap[op>>8]->storage.f); continue;
            case CODE_FVAR|RET_STR: args[numargs++].setstr(newstring(floatstr(*identmap[op>>8]->storage.f))); continue;
            case CODE_FVAR|RET_INT: args[numargs++].setint(int(*identmap[op>>8]->storage.f)); continue;
            case CODE_FVAR1: SETPC; setfvarchecked(identmap[op>>8], args[--numargs].f); continue;

            #define OFFSETARG(n) offset+n
            case CODE_COM|RET_NULL: case CODE_COM|RET_STR: case CODE_COM|RET_FLOAT: case CODE_COM|RET_INT:
            {
                SETPC;
                ident *id = identmap[op>>8];
                int offset = numargs-id->numargs;
                forcenull(result);
                if(SANDBOXED(id, IDF_SAFE)) sandboxdeny(id->name, "call");
                else
                {
                    int oldconvars = consolevars;
                    if(consolevars == 1 && consolerun && id->flags&IDF_NOECHO) consolevars = 0;
                    CSPERFINC(comcall);
                    CALLCOM(id->numargs)
                    consolevars = oldconvars;
                }
                forcearg(result, op&CODE_RET_MASK);
                freeargs(args, numargs, offset);
                continue;
            }
#ifndef STANDALONE
            case CODE_COMD|RET_NULL: case CODE_COMD|RET_STR: case CODE_COMD|RET_FLOAT: case CODE_COMD|RET_INT:
            {
                SETPC;
                ident *id = identmap[op>>8];
                int offset = numargs-(id->numargs-1);
                if(SANDBOXED(id, IDF_SAFE)) sandboxdeny(id->name, "call");
                else
                {
                    addreleaseaction(id, &args[offset], id->numargs-1);
                    int oldconvars = consolevars;
                    if(consolevars == 1 && consolerun && id->flags&IDF_NOECHO) consolevars = 0;
                    CALLCOM(id->numargs)
                    consolevars = oldconvars;
                }
                forcearg(result, op&CODE_RET_MASK);
                freeargs(args, numargs, offset);
                continue;
            }
#endif
            #undef OFFSETARG

            case CODE_COMV|RET_NULL: case CODE_COMV|RET_STR: case CODE_COMV|RET_FLOAT: case CODE_COMV|RET_INT:
            {
                SETPC;
                ident *id = identmap[op>>13];
                int callargs = (op>>8)&0x1F, offset = numargs-callargs;
                forcenull(result);
                if(SANDBOXED(id, IDF_SAFE)) sandboxdeny(id->name, "call");
                else ((comfunv)id->fun)(&args[offset], callargs);
                forcearg(result, op&CODE_RET_MASK);
                freeargs(args, numargs, offset);
                continue;
            }
            case CODE_COMC|RET_NULL: case CODE_COMC|RET_STR: case CODE_COMC|RET_FLOAT: case CODE_COMC|RET_INT:
            {
                SETPC;
                ident *id = identmap[op>>13];
                int callargs = (op>>8)&0x1F, offset = numargs-callargs;
                forcenull(result);
                if(SANDBOXED(id, IDF_SAFE)) sandboxdeny(id->name, "call");
                else
                {
                    vector<char> buf;
                    buf.reserve(MAXSTRLEN);
                    ((comfun1)id->fun)(conc(buf, &args[offset], callargs, true));
                }
                forcearg(result, op&CODE_RET_MASK);
                freeargs(args, numargs, offset);
                continue;
            }

            case CODE_CONC|RET_NULL: case CODE_CONC|RET_STR: case CODE_CONC|RET_FLOAT: case CODE_CONC|RET_INT:
            case CODE_CONCW|RET_NULL: case CODE_CONCW|RET_STR: case CODE_CONCW|RET_FLOAT: case CODE_CONCW|RET_INT:
            {
                int numconc = op>>8;
                char *s = conc(&args[numargs-numconc], numconc, (op&CODE_OP_MASK)==CODE_CONC);
                freeargs(args, numargs, numargs-numconc);
                args[numargs].setstr(s);
                forcearg(args[numargs], op&CODE_RET_MASK);
                numargs++;
                continue;
            }

            case CODE_CONCM|RET_NULL: case CODE_CONCM|RET_STR: case CODE_CONCM|RET_FLOAT: case CODE_CONCM|RET_INT:
            {
                int numconc = op>>8;
                char *s = conc(&args[numargs-numconc], numconc, false);
                freeargs(args, numargs, numargs-numconc);
                result.setstr(s);
                forcearg(result, op&CODE_RET_MASK);
                continue;
            }

            case CODE_ALIAS:
                SETPC;
                setalias(*identmap[op>>8], args[--numargs], (identflags&IDF_MAP)!=0);
                continue;
            case CODE_ALIASARG:
                setarg(*identmap[op>>8], args[--numargs]);
                continue;
            case CODE_ALIASU:
                SETPC;
                numargs -= 2;
                setalias(args[numargs].getstr(), args[numargs+1], (identflags&IDF_MAP)!=0);
                freearg(args[numargs]);
                continue;

            #define SKIPARGS(offset) offset
            case CODE_CALL|RET_NULL: case CODE_CALL|RET_STR: case CODE_CALL|RET_FLOAT: case CODE_CALL|RET_INT:
            {
                #define FORCERESULT { \
                    freeargs(args, numargs, SKIPARGS(offset)); \
                    forcearg(result, op&CODE_RET_MASK); \
                    continue; \
                }
                #define RUNALIAS runcodeas<LINES>
                #define CALLALIAS { \
                    identstack argstack[MAXARGS]; \
                    loopi(callargs) pusharg(*identmap[i], args[offset + i], argstack[i]); \
                    int oldargs = _numargs; \
                    _numargs = callargs; \
                    int oldflags = identflags; \
                    if(id->flags&IDF_MAP) identflags = (identflags|IDF_MAP)&~IDF_LIFTED; /* an alias the map made runs as Map script whoever calls it */ \
                    identlink aliaslink = { id, aliasstack, (1<<callargs)-1, argstack }; \
                    aliasstack = &aliaslink; \
                    CSPERFINC(aliascall); \
                    if(!id->code) \
                    { \
                        CSPERFINC(aliascompile); \
                        id->code = compilecodeat(id->getstr(), id->defsrc, id->stack ? 0 : id->defline); /* a local's value isn't the defined one */ \
                    } \
                    uint *code = id->code; \
                    code[0] += 0x100; \
                    RUNALIAS(code+1, result); \
                    code[0] -= 0x100; \
                    if(int(code[0]) < 0x100) delete[] code; \
                    aliasstack = aliaslink.next; \
                    identflags = oldflags; \
                    loopi(callargs) poparg(*identmap[i]); \
                    for(int argmask = aliaslink.usedargs&(~0U<<callargs), i = callargs; argmask; i++) \
                        if(argmask&(1<<i)) { poparg(*identmap[i]); argmask &= ~(1<<i); } \
                    forcearg(result, op&CODE_RET_MASK); \
                    _numargs = oldargs; \
                    numargs = SKIPARGS(offset); \
                }
                SETPC;
                forcenull(result);
                ident *id = identmap[op>>13];
                int callargs = (op>>8)&0x1F, offset = numargs-callargs;
                if(id->flags&IDF_UNKNOWN)
                {
                    debugcode("Unknown command: %s", id->name);
                    FORCERESULT;
                }
                CALLALIAS;
                continue;
            }
            case CODE_CALLARG|RET_NULL: case CODE_CALLARG|RET_STR: case CODE_CALLARG|RET_FLOAT: case CODE_CALLARG|RET_INT:
            {
                SETPC;
                forcenull(result);
                ident *id = identmap[op>>13];
                int callargs = (op>>8)&0x1F, offset = numargs-callargs;
                if(!(aliasstack->usedargs&(1<<id->index))) FORCERESULT;
                CALLALIAS;
                continue;
            }
            #undef SKIPARGS

            #define SKIPARGS(offset) offset-1
            case CODE_CALLU|RET_NULL: case CODE_CALLU|RET_STR: case CODE_CALLU|RET_FLOAT: case CODE_CALLU|RET_INT:
            {
                SETPC;
                int callargs = op>>8, offset = numargs-callargs;
                tagval &idarg = args[offset-1];
                if(idarg.type != VAL_STR && idarg.type != VAL_MACRO && idarg.type != VAL_CSTR)
                {
                litval:
                    freearg(result);
                    result = idarg;
                    forcearg(result, op&CODE_RET_MASK);
                    while(--numargs >= offset) freearg(args[numargs]);
                    continue;
                }
                CSPERFINC(strlookup);
                ident *id = idents.access(idarg.s);
                bool idrewrite = !id || (id->flags&IDF_REWRITE && (!(identflags&IDF_MAP) || !(id->flags&IDF_MAP)));
                if(idrewrite)
                {
                noid:
                    if(checknumber(idarg.s)) goto litval;
                    if(offset == 1 && idrewrite)
                    {
                        if((identflags&(IDF_MAP|IDF_LIFTED)) == IDF_MAP)
                        { // an unknown command or a game variable would go to the server
                            sandboxdeny(idarg.s, "call");
                            FORCERESULT;
                        }
                        if(server::rewritecommand(id, args, numargs)) FORCERESULT;
                    }
                    debugcode("Unknown command: %s", idarg.s);
                    forcenull(result);
                    FORCERESULT;
                }
                forcenull(result);
                int oldconvars = consolevars;
                if(consolevars == 1 && consolerun && id->flags&IDF_NOECHO) consolevars = 0;
                switch(id->type)
                {
                    default:
                        if(!id->fun) FORCERESULT;
                        // fall-through
                    case ID_COMMAND:
                        freearg(idarg);
                        callcommand(id, &args[offset], callargs);
                        forcearg(result, op&CODE_RET_MASK);
                        numargs = offset - 1;
                        consolevars = oldconvars;
                        continue;
                    case ID_LOCAL:
                    {
                        identstack locals[MAXARGS];
                        freearg(idarg);
                        loopj(callargs) pushalias(*forceident(args[offset+j]), locals[j]);
                        code = runcodeas<LINES>(code, result);
                        loopj(callargs) popalias(*args[offset+j].id);
                        consolevars = oldconvars;
                        goto exit;
                    }
                    case ID_VAR:
                        if(callargs <= 0) printvar(id); else setvarchecked(id, &args[offset], callargs);
                        consolevars = oldconvars;
                        FORCERESULT;
                    case ID_FVAR:
                        if(callargs <= 0) printvar(id); else setfvarchecked(id, forcefloat(args[offset]));
                        consolevars = oldconvars;
                        FORCERESULT;
                    case ID_SVAR:
                        if(callargs <= 0) printvar(id); else setsvarchecked(id, forcestr(args[offset]));
                        consolevars = oldconvars;
                        FORCERESULT;
                    case ID_ALIAS:
                        if(id->index < MAXARGS && !(aliasstack->usedargs&(1<<id->index))) FORCERESULT;
                        if(id->valtype==VAL_NULL) goto noid;
                        freearg(idarg);
                        CALLALIAS;
                        consolevars = oldconvars;
                        continue;
                }
                consolevars = oldconvars;
            }
            #undef SKIPARGS
        }
    }
spent: // the Sandbox stops Map script that ran out of steps, leaving the rest of its code unrun
    sandboxspend();
    loopk(numargs) freearg(args[k]);
    freearg(result);
    result.setnull();
    code = skipcode(code - 1);
exit:
    if(LINES) curframe = frame.prev;
    commandret = prevret;
    --rundepth;
#ifdef CSPERF
    if(!rundepth) csperf.runticks += SDL_GetPerformanceCounter() - starttime;
#endif
    if(!rundepth && compilecacheflush) clearcompilecache();

    if(debugruncodestack)
    {
        uintptr_t runcodestack_min = (uintptr_t)&runcodestack_min;
        uintptr_t runcodestack_kB = (runcodestack_max - runcodestack_min) / 1024;
        static int runcodestackmillis = 0;
        if(lastmillis - runcodestackmillis >= 1000)
        {
            runcodestack = 0;
            runcodestackmillis = lastmillis;
        }

        if(uintptr_t(runcodestack) < runcodestack_kB) runcodestack = int(runcodestack_kB);
    }

    return code;
}

static const uint *runcode(const uint *code, tagval &result)
{
    // while a file loads, what it runs notes lines too, so definitions made there aren't credited to the file's statement
    return dbgscriptlines || curload ? runcodeas<true>(code, result) : runcodeas<false>(code, result);
}

void executeret(const uint *code, tagval &result)
{
    runcode(code, result);
}

void executeret(const char *p, tagval &result)
{
    vector<uint> code;
    code.reserve(64);
    compilemain(code, p, VAL_ANY);
    runcode(code.getbuf()+1, result);
    if(int(code[0]) >= 0x100) code.disown();
}

void executeret(ident *id, tagval *args, int numargs, bool lookup, tagval &result)
{
    result.setnull();
    ++rundepth;
    tagval *prevret = commandret;
    commandret = &result;
    if(rundepth > MAXRUNDEPTH) debugcode("Exceeded recursion limit");
    else if(id)
    {
        int oldconvars = consolevars;
        if(consolevars == 1 && consolerun && id->flags&IDF_NOECHO) consolevars = 0;
        switch(id->type)
        {
            default:
                if(!id->fun) break;
                // fall-through
            case ID_COMMAND:
                if(numargs < id->numargs)
                {
                    tagval buf[MAXARGS];
                    memcpy(buf, args, numargs*sizeof(tagval));
                    callcommand(id, buf, numargs, lookup);
                }
                else callcommand(id, args, numargs, lookup);
                numargs = 0;
                break;
            case ID_VAR:
                if(numargs <= 0) printvar(id); else setvarchecked(id, args, numargs);
                break;
            case ID_FVAR:
                if(numargs <= 0) printvar(id); else setfvarchecked(id, forcefloat(args[0]));
                break;
            case ID_SVAR:
                if(numargs <= 0) printvar(id); else setsvarchecked(id, forcestr(args[0]));
                break;
            case ID_ALIAS:
                if(id->index < MAXARGS && !(aliasstack->usedargs&(1<<id->index))) break;
                if(id->valtype==VAL_NULL) break;
                #define callargs numargs
                #define offset 0
                #define op RET_NULL
                #define SKIPARGS(offset) offset
                #undef RUNALIAS
                #define RUNALIAS runcode
                CALLALIAS;
                #undef callargs
                #undef offset
                #undef op
                #undef SKIPARGS
                break;
        }
        consolevars = oldconvars;
    }
    freeargs(args, numargs, 0);
    commandret = prevret;
    --rundepth;
    if(!rundepth && compilecacheflush) clearcompilecache();
}

char *executestr(const uint *code)
{
    tagval result;
    runcode(code, result);
    if(result.type == VAL_NULL) return NULL;
    forcestr(result);
    return result.s;
}

char *executestr(const char *p)
{
    tagval result;
    executeret(p, result);
    if(result.type == VAL_NULL) return NULL;
    forcestr(result);
    return result.s;
}

ICOMMAND(IDF_NOECHO|IDF_SAFE, execute, "s", (char *s), commandret->setstr(executestr(s)));

ICOMMAND(IDF_NOECHO|IDF_SAFE, execid, "V", (tagval *args, int numargs),
{
    if(numargs <= 0) return;
    ident *id = idents.access(args[0].getstr());
    if(!id) return;
    executeret(id, numargs > 1 ? &args[1] : NULL, numargs > 1 ? numargs - 1 : 0);
});

char *executestr(ident *id, tagval *args, int numargs, bool lookup)
{
    tagval result;
    executeret(id, args, numargs, lookup, result);
    if(result.type == VAL_NULL) return NULL;
    forcestr(result);
    return result.s;
}

char *execidentstr(const char *name, bool lookup)
{
    ident *id = idents.access(name);
    return id ? executestr(id, NULL, 0, lookup) : NULL;
}

int execute(const uint *code)
{
    tagval result;
    runcode(code, result);
    int i = result.getint();
    freearg(result);
    return i;
}

int execute(const char *p)
{
    vector<uint> code;
    code.reserve(64);
    compilemain(code, p, VAL_INT);
    tagval result;
    runcode(code.getbuf()+1, result);
    if(int(code[0]) >= 0x100) code.disown();
    int i = result.getint();
    freearg(result);
    return i;
}

int execute(const char *p, bool nonmapdef)
{
    int oldflags = identflags;
    if(nonmapdef) identflags &= ~IDF_MAP;
    int result = execute(p);
    if(nonmapdef) identflags = oldflags;
    return result;
}

int execute(ident *id, tagval *args, int numargs, bool lookup)
{
    tagval result;
    executeret(id, args, numargs, lookup, result);
    int i = result.getint();
    freearg(result);
    return i;
}

int execident(const char *name, int noid, bool lookup)
{
    ident *id = idents.access(name);
    return id ? execute(id, NULL, 0, lookup) : noid;
}

float executefloat(const uint *code)
{
    tagval result;
    runcode(code, result);
    float f = result.getfloat();
    freearg(result);
    return f;
}

float executefloat(const char *p)
{
    tagval result;
    executeret(p, result);
    float f = result.getfloat();
    freearg(result);
    return f;
}

float executefloat(ident *id, tagval *args, int numargs, bool lookup)
{
    tagval result;
    executeret(id, args, numargs, lookup, result);
    float f = result.getfloat();
    freearg(result);
    return f;
}

float execidentfloat(const char *name, float noid, bool lookup)
{
    ident *id = idents.access(name);
    return id ? executefloat(id, NULL, 0, lookup) : noid;
}

bool executebool(const uint *code)
{
    tagval result;
    runcode(code, result);
    bool b = getbool(result);
    freearg(result);
    return b;
}

bool executebool(const char *p)
{
    tagval result;
    executeret(p, result);
    bool b = getbool(result);
    freearg(result);
    return b;
}

bool executebool(ident *id, tagval *args, int numargs, bool lookup)
{
    tagval result;
    executeret(id, args, numargs, lookup, result);
    bool b = getbool(result);
    freearg(result);
    return b;
}

bool execidentbool(const char *name, bool noid, bool lookup)
{
    ident *id = idents.access(name);
    return id ? executebool(id, NULL, 0, lookup) : noid;
}

// runs a loaded file as execute does, with its positions known while it compiles and runs
static void execsource(const char *buf, int src)
{
    compilesource cs = { buf, buf + strlen(buf), buf, src, 1, 1 }, *oldsrc = compilesrc;
    compilesrc = &cs;
    vector<uint> code;
    code.reserve(64);
    compilemain(code, buf, VAL_INT);
    compilesrc = oldsrc;
    const uint *table = linetable(code.getbuf());
    loadsource ls = { code.getbuf(), table, 0 }, *oldload = curload;
    curload = &ls;
    tagval result;
    runcodeas<true>(code.getbuf()+1, result); // loading is one-off, so it always notes lines
    curload = oldload;
    if(int(code[0]) >= 0x100) code.disown();
    freearg(result);
}

bool execfile(const char *cfgfile, bool msg, int flags)
{
    string s;
    copystring(s, cfgfile);
#ifdef STANDALONE
    char *buf = loadfile(s, NULL);
#else
    char *buf = loadingmodel ? loadmodelscript(s) : loadfile(s, NULL);
#endif
    if(!buf)
    {
        if(msg || verbose >= 2) conoutf(colourred, "Could not read %s", cfgfile);
        return false;
    }
    if(identflags&IDF_MAP) flags = 0; // Map script can't lift the Sandbox or skip the variable checks
    int oldflags = identflags, oldversion = versioning;
    if(flags&EXEC_NOMAP) identflags &= ~IDF_MAP;
    if(flags&EXEC_VERSION) versioning = flags&EXEC_BUILTIN ? 2 : 1;
    scriptscope scope(SCRIPT_FILE, cfgfile);
    execsource(buf, scriptsource(cfgfile));
    if(flags&EXEC_NOMAP) identflags = oldflags;
    if(flags&EXEC_VERSION) versioning = oldversion;
    delete[] buf;
    if(verbose >= 2) conoutf(colourgrey, "Loaded script %s", cfgfile);
    return true;
}
ICOMMAND(IDF_NOECHO, exec, "sib", (char *file, int *flags, int *msg), intret(execfile(file, *msg != 0, *flags) ? 1 : 0));

const char *escapestring(const char *s)
{
    stridx = (stridx + 1)%MAXRET;
    vector<char> &buf = strbuf[stridx];
    buf.setsize(0);
    buf.add('"');
    for(; *s; s++) switch(*s)
    {
        case '\n': buf.put("^n", 2); break;
        case '\r': buf.put("^r", 2); break;
        case '\t': buf.put("^t", 2); break;
        case '\f': buf.put("^f", 2); break;
        case '"': buf.put("^\"", 2); break;
        case '^': buf.put("^^", 2); break;
        default: buf.add(*s); break;
    }
    buf.put("\"\0", 2);
    return buf.getbuf();
}

ICOMMAND(IDF_SAFE, escape, "s", (char *s), result(escapestring(s)));
ICOMMAND(IDF_SAFE, unescape, "s", (char *s),
{
    int len = strlen(s);
    char *d = newstring(len);
    unescapestring(d, s, &s[len]);
    stringret(d);
});

const char *escapeid(const char *s)
{
    const char *end = s + strcspn(s, "\"/;()[]@ \f\t\r\n\0");
    return *end ? escapestring(s) : s;
}

bool validateblock(const char *s)
{
    const int maxbrak = 100;
    static char brakstack[maxbrak];
    int brakdepth = 0;
    for(; *s; s++) switch(*s)
    {
        case '[': case '(': if(brakdepth >= maxbrak) return false; brakstack[brakdepth++] = *s; break;
        case ']': if(brakdepth <= 0 || brakstack[--brakdepth] != '[') return false; break;
        case ')': if(brakdepth <= 0 || brakstack[--brakdepth] != '(') return false; break;
        case '"': s = parsestring(s + 1); if(*s != '"') return false; break;
        case '/': if(s[1] == '/') return false; break;
        case '@': case '\f': return false;
    }
    return brakdepth == 0;
}

void changedvars()
{
    vector<ident *> ids;
    enumerate(idents, ident, id, if(id.flags&IDF_MAP) ids.add(&id));
    ids.sortname();
    loopv(ids) printvar(ids[i]);
}
COMMAND(0, changedvars, "");

// below the commands that implement a small imperative language. thanks to the semantics of
// () and [] expressions, any control construct can be defined trivially.

static string retbuf[MAXRET];
static int retidx = 0;

const char *intstr(int v)
{
    retidx = (retidx + 1)%MAXRET;
    intformat(retbuf[retidx], v);
    return retbuf[retidx];
}

const char *intstr(ident *id)
{
    retidx = (retidx + 1)%MAXRET;
    formatstring(retbuf[retidx], id->flags&IDF_HEX && *id->storage.i >= 0 ? (id->maxval==0xFFFFFF ? "0x%.6X" : (uint(id->maxval)==0xFFFFFFFFU ? "0x%.8X" : "0x%X")) : "%d", id->flags&IDF_HEX && uint(id->maxval)==0xFFFFFFFFU ? uint(*id->storage.i) : *id->storage.i);
    return retbuf[retidx];
}

void intret(int v)
{
    commandret->setint(v);
}

const char *floatstr(float v)
{
    CSPERFINC(floatstr);
    retidx = (retidx + 1)%MAXRET;
    floatformat(retbuf[retidx], v);
    return retbuf[retidx];
}

void floatret(float v)
{
    commandret->setfloat(v);
}

const char *numberstr(double v)
{
    retidx = (retidx + 1)%MAXRET;
    numberformat(retbuf[retidx], v);
    return retbuf[retidx];
}

void numberret(double v)
{
    int i = int(v);
    if(v == i) commandret->setint(i);
    else commandret->setfloat(v);
}

#undef ICOMMANDNAME
#define ICOMMANDNAME(name) _stdcmd
#undef ICOMMANDSNAME
#define ICOMMANDSNAME _stdcmd

ICOMMANDK(IDF_SAFE, do, ID_DO, "e", (uint *body), executeret(body, *commandret));

static void doargs(uint *body)
{
    if(aliasstack != &noalias)
    {
        UNDOARGS
        executeret(body, *commandret);
        REDOARGS
    }
    else executeret(body, *commandret);
}
COMMANDK(IDF_SAFE, doargs, ID_DOARGS, "e");

ICOMMANDK(IDF_SAFE, if, ID_IF, "tee", (tagval *cond, uint *t, uint *f), executeret(getbool(*cond) ? t : f, *commandret));
ICOMMAND(IDF_SAFE, ?, "tTT", (tagval *cond, tagval *t, tagval *f), result(*(getbool(*cond) ? t : f)));

ICOMMAND(IDF_SAFE, pushif, "rTe", (ident *id, tagval *v, uint *code),
{
    if(id->type != ID_ALIAS || id->index < MAXARGS) return;
    if(getbool(*v))
    {
        identstack stack;
        pusharg(*id, *v, stack);
        v->type = VAL_NULL;
        id->flags &= ~IDF_UNKNOWN;
        executeret(code, *commandret);
        poparg(*id);
    }
});

void loopiter(ident *id, identstack &stack, const tagval &v)
{
    if(id->stack != &stack)
    {
        pusharg(*id, v, stack);
        id->flags &= ~IDF_UNKNOWN;
    }
    else
    {
        if(id->valtype == VAL_STR) freeidentstr(id->val.s);
        cleancode(*id);
        id->setval(v);
    }
}

void loopend(ident *id, identstack &stack)
{
    if(id->stack == &stack) poparg(*id);
}

static inline void setiter(ident &id, int i, identstack &stack)
{
    if(id.stack == &stack)
    {
        if(id.valtype != VAL_INT)
        {
            if(id.valtype == VAL_STR) freeidentstr(id.val.s);
            cleancode(id);
            id.valtype = VAL_INT;
        }
        id.val.i = i;
    }
    else
    {
        tagval t;
        t.setint(i);
        pusharg(id, t, stack);
        id.flags &= ~IDF_UNKNOWN;
    }
}

static inline void doloop(ident &id, int offset, int n, int step, bool rev, uint *body)
{
    if(n <= 0 || id.type != ID_ALIAS) return;
    identstack stack;
    if(rev)
    {
        loopirev(n)
        {
            setiter(id, offset + i*step, stack);
            execute(body);
            if(sandboxspent()) break;
        }
    }
    else
    {
        loopi(n)
        {
            setiter(id, offset + i*step, stack);
            execute(body);
            if(sandboxspent()) break;
        }
    }
    poparg(id);
}

ICOMMAND(IDF_SAFE, loop, "rie", (ident *id, int *n, uint *body), doloop(*id, 0, *n, 1, false, body));
ICOMMAND(IDF_SAFE, loop+, "riie", (ident *id, int *offset, int *n, uint *body), doloop(*id, *offset, *n, 1, false, body));
ICOMMAND(IDF_SAFE, loop*, "riie", (ident *id, int *step, int *n, uint *body), doloop(*id, 0, *n, *step, false, body));
ICOMMAND(IDF_SAFE, loop+*, "riiie", (ident *id, int *offset, int *step, int *n, uint *body), doloop(*id, *offset, *n, *step, false, body));
ICOMMAND(IDF_SAFE, looprev, "rie", (ident *id, int *n, uint *body), doloop(*id, 0, *n, 1, true, body));
ICOMMAND(IDF_SAFE, looprev+, "riie", (ident *id, int *offset, int *n, uint *body), doloop(*id, *offset, *n, 1, true, body));
ICOMMAND(IDF_SAFE, looprev*, "riie", (ident *id, int *step, int *n, uint *body), doloop(*id, 0, *n, *step, true, body));
ICOMMAND(IDF_SAFE, looprev+*, "riiie", (ident *id, int *offset, int *step, int *n, uint *body), doloop(*id, *offset, *n, *step, true, body));

static inline void loopwhile(ident &id, int offset, int n, int step, bool rev, uint *cond, uint *body)
{
    if(n <= 0 || id.type!=ID_ALIAS) return;
    identstack stack;
    if(rev)
    {
        loopirev(n)
        {
            setiter(id, offset + i*step, stack);
            if(!executebool(cond) || sandboxspent()) break;
            execute(body);
            if(sandboxspent()) break;
        }
    }
    else
    {
        loopi(n)
        {
            setiter(id, offset + i*step, stack);
            if(!executebool(cond) || sandboxspent()) break;
            execute(body);
            if(sandboxspent()) break;
        }
    }
    poparg(id);
}
ICOMMAND(IDF_SAFE, loopwhile, "riee", (ident *id, int *n, uint *cond, uint *body), loopwhile(*id, 0, *n, 1, false, cond, body));
ICOMMAND(IDF_SAFE, loopwhile+, "riiee", (ident *id, int *offset, int *n, uint *cond, uint *body), loopwhile(*id, *offset, *n, 1, false, cond, body));
ICOMMAND(IDF_SAFE, loopwhile*, "riiee", (ident *id, int *step, int *n, uint *cond, uint *body), loopwhile(*id, 0, *n, *step, false, cond, body));
ICOMMAND(IDF_SAFE, loopwhile+*, "riiiee", (ident *id, int *offset, int *step, int *n, uint *cond, uint *body), loopwhile(*id, *offset, *n, *step, false, cond, body));
ICOMMAND(IDF_SAFE, loopwhilerev, "riee", (ident *id, int *n, uint *cond, uint *body), loopwhile(*id, 0, *n, 1, true, cond, body));
ICOMMAND(IDF_SAFE, loopwhilerev+, "riiee", (ident *id, int *offset, int *n, uint *cond, uint *body), loopwhile(*id, *offset, *n, 1, true, cond, body));
ICOMMAND(IDF_SAFE, loopwhilerev*, "riiee", (ident *id, int *step, int *n, uint *cond, uint *body), loopwhile(*id, 0, *n, *step, true, cond, body));
ICOMMAND(IDF_SAFE, loopwhilerev+*, "riiiee", (ident *id, int *offset, int *step, int *n, uint *cond, uint *body), loopwhile(*id, *offset, *n, *step, true, cond, body));

ICOMMAND(IDF_SAFE, while, "ee", (uint *cond, uint *body), while(executebool(cond) && !sandboxspent()) { execute(body); });

static inline void loopconc(ident &id, int offset, int n, int step, bool rev, uint *body, bool space)
{
    if(n <= 0 || id.type != ID_ALIAS) return;
    identstack stack;
    vector<char> s;
    if(rev)
    {
        loopirev(n)
        {
            setiter(id, offset + i*step, stack);
            tagval v;
            executeret(body, v);
            const char *vstr = v.getstr();
            int len = strlen(vstr);
            if(space && i) s.add(' ');
            s.put(vstr, len);
            freearg(v);
            if(sandboxspent()) break;
        }
    }
    else
    {
        loopi(n)
        {
            setiter(id, offset + i*step, stack);
            tagval v;
            executeret(body, v);
            const char *vstr = v.getstr();
            int len = strlen(vstr);
            if(space && i) s.add(' ');
            s.put(vstr, len);
            freearg(v);
            if(sandboxspent()) break;
        }
    }
    if(n > 0) poparg(id);
    s.add('\0');
    commandret->setstr(s.disown());
}
ICOMMAND(IDF_SAFE, loopconcat, "rie", (ident *id, int *n, uint *body), loopconc(*id, 0, *n, 1, false, body, true));
ICOMMAND(IDF_SAFE, loopconcat+, "riie", (ident *id, int *offset, int *n, uint *body), loopconc(*id, *offset, *n, 1, false, body, true));
ICOMMAND(IDF_SAFE, loopconcat*, "riie", (ident *id, int *step, int *n, uint *body), loopconc(*id, 0, *n, *step, false, body, true));
ICOMMAND(IDF_SAFE, loopconcat+*, "riiie", (ident *id, int *offset, int *step, int *n, uint *body), loopconc(*id, *offset, *n, *step, false, body, true));
ICOMMAND(IDF_SAFE, loopconcatword, "rie", (ident *id, int *n, uint *body), loopconc(*id, 0, *n, 1, false, body, false));
ICOMMAND(IDF_SAFE, loopconcatword+, "riie", (ident *id, int *offset, int *n, uint *body), loopconc(*id, *offset, *n, 1, false, body, false));
ICOMMAND(IDF_SAFE, loopconcatword*, "riie", (ident *id, int *step, int *n, uint *body), loopconc(*id, 0, *n, *step, false, body, false));
ICOMMAND(IDF_SAFE, loopconcatword+*, "riiie", (ident *id, int *offset, int *step, int *n, uint *body), loopconc(*id, *offset, *n, *step, false, body, false));
ICOMMAND(IDF_SAFE, loopconcatrev, "rie", (ident *id, int *n, uint *body), loopconc(*id, 0, *n, 1, true, body, true));
ICOMMAND(IDF_SAFE, loopconcatrev+, "riie", (ident *id, int *offset, int *n, uint *body), loopconc(*id, *offset, *n, 1, true, body, true));
ICOMMAND(IDF_SAFE, loopconcatrev*, "riie", (ident *id, int *step, int *n, uint *body), loopconc(*id, 0, *n, *step, true, body, true));
ICOMMAND(IDF_SAFE, loopconcatrev+*, "riiie", (ident *id, int *offset, int *step, int *n, uint *body), loopconc(*id, *offset, *n, *step, true, body, true));
ICOMMAND(IDF_SAFE, loopconcatwordrev, "rie", (ident *id, int *n, uint *body), loopconc(*id, 0, *n, 1, true, body, false));
ICOMMAND(IDF_SAFE, loopconcatwordrev+, "riie", (ident *id, int *offset, int *n, uint *body), loopconc(*id, *offset, *n, 1, true, body, false));
ICOMMAND(IDF_SAFE, loopconcatwordrev*, "riie", (ident *id, int *step, int *n, uint *body), loopconc(*id, 0, *n, *step, true, body, false));
ICOMMAND(IDF_SAFE, loopconcatwordrev+*, "riiie", (ident *id, int *offset, int *step, int *n, uint *body), loopconc(*id, *offset, *n, *step, true, body, false));

void concat(tagval *v, int n)
{
    commandret->setstr(conc(v, n, true));
}
COMMAND(IDF_SAFE, concat, "V");

void concatword(tagval *v, int n)
{
    commandret->setstr(conc(v, n, false));
}
COMMAND(IDF_SAFE, concatword, "V");

void append(ident *id, tagval *v, bool space)
{
    if(id->type != ID_ALIAS || v->type == VAL_NULL) return;
    tagval r;
    const char *prefix = id->getstr();
    if(prefix[0]) r.setstr(conc(v, 1, space, prefix));
    else v->getval(r);
    if(id->index < MAXARGS) setarg(*id, r);
    else setalias(*id, r, (identflags&IDF_MAP)!=0);
}
ICOMMAND(IDF_SAFE, append, "rt", (ident *id, tagval *v), append(id, v, true));
ICOMMAND(IDF_SAFE, appendword, "rt", (ident *id, tagval *v), append(id, v, false));

void result(tagval &v)
{
    *commandret = v;
    v.type = VAL_NULL;
}

void stringret(char *s)
{
    commandret->setstr(s);
}

void result(const char *s)
{
    commandret->setstr(newstring(s));
}

void result(const vec &v)
{
    defformatstring(s, "%s %s %s", floatstr(v.x), floatstr(v.y), floatstr(v.z));
    commandret->setstr(newstring(s));
}

ICOMMANDK(IDF_SAFE, result, ID_RESULT, "T", (tagval *v),
{
    *commandret = *v;
    v->type = VAL_NULL;
});

void format(tagval *args, int numargs)
{
    vector<char> s;
    const char *f = args[0].getstr();
    while(*f)
    {
        int c = *f++;
        if(c == '%')
        {
            int i = *f++;
            if(i >= '1' && i <= '9')
            {
                i -= '0';
                const char *sub = i < numargs ? args[i].getstr() : "";
                while(*sub) s.add(*sub++);
            }
            else s.add(i);
        }
        else s.add(c);
    }
    s.add('\0');
    commandret->setstr(s.disown());
}
COMMAND(IDF_SAFE, format, "V");

static const char *liststart = NULL, *listend = NULL, *listquotestart = NULL, *listquoteend = NULL;

static inline void skiplist(const char *&p)
{
    for(;;)
    {
        p += strspn(p, " \t\r\n");
        if(p[0]!='/' || p[1]!='/') break;
        p += strcspn(p, "\n\0");
    }
}

static bool parselist(const char *&s, const char *&start = liststart, const char *&end = listend, const char *&quotestart = listquotestart, const char *&quoteend = listquoteend)
{
    CSPERFINC(parselist);
    skiplist(s);
    switch(*s)
    {
        case '"': quotestart = s++; start = s; s = parsestring(s); end = s; if(*s == '"') s++; quoteend = s; break;
        case '(': case '[':
            quotestart = s;
            start = s+1;
            for(int braktype = *s++, brak = 1;;)
            {
                s += strcspn(s, "\"/;()[]\0");
                int c = *s++;
                switch(c)
                {
                    case '\0': s--; quoteend = end = s; return true;
                    case '"': s = parsestring(s); if(*s == '"') s++; break;
                    case '/': if(*s == '/') s += strcspn(s, "\n\0"); break;
                    case '(': case '[': if(c == braktype) brak++; break;
                    case ')': if(braktype == '(' && --brak <= 0) goto endblock; break;
                    case ']': if(braktype == '[' && --brak <= 0) goto endblock; break;
                }
            }
        endblock:
            end = s-1;
            quoteend = s;
            break;
        case '\0': case ')': case ']': return false;
        default: quotestart = start = s; s = parseword(s); quoteend = end = s; break;
    }
    skiplist(s);
    if(*s == ';') s++;
    return true;
}

static inline char *listelem(const char *start = liststart, const char *end = listend, const char *quotestart = listquotestart)
{
    CSPERFINC(listelem);
    size_t len = end-start;
    char *s = newstring(len);
    if(*quotestart == '"') unescapestring(s, start, end);
    else { memcpy(s, start, len); s[len] = '\0'; }
    return s;
}

void explodelist(const char *s, vector<char *> &elems, int limit)
{
    const char *start, *end, *qstart;
    while((limit < 0 || elems.length() < limit) && parselist(s, start, end, qstart))
        elems.add(listelem(start, end, qstart));
}

char *indexlist(const char *s, int pos)
{
    loopi(pos) if(!parselist(s)) return newstring("");
    const char *start, *end, *qstart;
    return parselist(s, start, end, qstart) ? listelem(start, end, qstart) : newstring("");
}

int listlen(const char *s)
{
    CSPERFINC(listlen);
    int n = 0;
    while(parselist(s)) n++;
    return n;
}
ICOMMAND(IDF_SAFE, listlen, "s", (char *s), intret(listlen(s)));

const char *indexlist(const char *s, int pos, int &len)
{
    loopi(pos) if(!parselist(s)) break;
    const char *start = s, *end = s;
    parselist(s, start, end);
    len = end-start;
    return start;
}

void at(tagval *args, int numargs)
{
    CSPERFINC(at);
    if(!numargs) return;
    const char *start = args[0].getstr(), *end = start + strlen(start), *qstart = "";
    for(int i = 1; i < numargs; i++)
    {
        const char *list = start;
        int pos = args[i].getint();
        if(pos < 0) pos = listlen(list)+pos;
        for(; pos > 0; pos--) if(!parselist(list)) break;
        if(pos > 0 || !parselist(list, start, end, qstart)) start = end = qstart = "";
    }
    commandret->setstr(listelem(start, end, qstart));
}
COMMAND(IDF_SAFE, at, "si1V");

void substr(char *s, int *start, int *count, int *numargs)
{
    int len = strlen(s), offset = clamp(*start, 0, len);
    commandret->setstr(newstring(&s[offset], *numargs >= 3 ? clamp(*count, 0, len - offset) : len - offset));
}
COMMAND(IDF_SAFE, substr, "siiN");

void chopstr(char *s, int *lim, char *ellipsis)
{
    int len = strlen(s), maxlen = abs(*lim);
    if(len > maxlen)
    {
        int elen = strlen(ellipsis);
        maxlen = max(maxlen, elen);
        char *chopped = newstring(maxlen);
        if(*lim < 0)
        {
            memcpy(chopped, ellipsis, elen);
            memcpy(&chopped[elen], &s[len - (maxlen - elen)], maxlen - elen);
        }
        else
        {
            memcpy(chopped, s, maxlen - elen);
            memcpy(&chopped[maxlen - elen], ellipsis, elen);
        }
        chopped[maxlen] = '\0';
        commandret->setstr(chopped);
    }
    else result(s);
}
COMMAND(IDF_SAFE, chopstr, "sis");

void sublist(const char *s, int *skip, int *count, int *numargs)
{
    int offset = max(*skip, 0), len = *numargs >= 3 ? max(*count, 0) : -1;
    loopi(offset) if(!parselist(s)) break;
    if(len < 0) { if(offset > 0) skiplist(s); commandret->setstr(newstring(s)); return; }
    const char *list = s, *start, *end, *qstart, *qend = s;
    if(len > 0 && parselist(s, start, end, list, qend)) while(--len > 0 && parselist(s, start, end, qstart, qend));
    commandret->setstr(newstring(list, qend - list));
}
COMMAND(IDF_SAFE, sublist, "siiN");

ICOMMAND(IDF_SAFE, stripcolors, "s", (char *s),
{
    size_t len = strlen(s);
    char *d = newstring(len);
    filterstring(d, s, false, true, true, false, false, len);
    stringret(d);
});

static inline void setiter(ident &id, char *val, identstack &stack)
{
    if(id.stack == &stack)
    {
        if(id.valtype == VAL_STR) freeidentstr(id.val.s);
        else id.valtype = VAL_STR;
        cleancode(id);
        id.val.s = val;
    }
    else
    {
        tagval t;
        t.setstr(val);
        pusharg(id, t, stack);
        id.flags &= ~IDF_UNKNOWN;
    }
}

void listfind(ident *id, const char *list, const uint *body)
{
    if(id->type!=ID_ALIAS) { intret(-1); return; }
    identstack stack;
    int n = -1;
    lockstr locked(list);
    for(const char *s = list, *start, *end; parselist(s, start, end);)
    {
        ++n;
        setiter(*id, newstring(start, end-start), stack);
        if(executebool(body)) { intret(n); goto found; }
        if(sandboxspent()) break;
    }
    intret(-1);
found:
    if(n >= 0) poparg(*id);
}
COMMAND(IDF_SAFE, listfind, "rse");

void listassoc(ident *id, const char *list, const uint *body)
{
    if(id->type!=ID_ALIAS) return;
    identstack stack;
    int n = -1;
    lockstr locked(list);
    for(const char *s = list, *start, *end, *qstart; parselist(s, start, end);)
    {
        ++n;
        setiter(*id, newstring(start, end-start), stack);
        if(executebool(body)) { if(parselist(s, start, end, qstart)) stringret(listelem(start, end, qstart)); break; }
        if(!parselist(s) || sandboxspent()) break;
    }
    if(n >= 0) poparg(*id);
}
COMMAND(IDF_SAFE, listassoc, "rse");

#define LISTFIND(name, fmt, type, init, cmp) \
    ICOMMAND(IDF_SAFE, name, "s" fmt "i", (char *list, type *val, int *skip), \
    { \
        int n = 0; \
        init; \
        for(const char *s = list, *start, *end, *qstart; parselist(s, start, end, qstart); n++) \
        { \
            if(cmp) { intret(n); return; } \
            loopi(*skip) { if(!parselist(s)) goto notfound; n++; } \
        } \
    notfound: \
        intret(-1); \
    });
LISTFIND(listfind=, "i", int, , parseint(start) == *val);
LISTFIND(listfind=f, "f", float, , parsefloat(start) == *val);
LISTFIND(listfind=s, "s", char, int len = (int)strlen(val), int(end-start) == len && !memcmp(start, val, len));

#define LISTASSOC(name, fmt, type, init, cmp) \
    ICOMMAND(IDF_SAFE, name, "s" fmt, (char *list, type *val), \
    { \
        init; \
        for(const char *s = list, *start, *end, *qstart; parselist(s, start, end);) \
        { \
            if(cmp) { if(parselist(s, start, end, qstart)) stringret(listelem(start, end, qstart)); return; } \
            if(!parselist(s)) break; \
        } \
    });
LISTASSOC(listassoc=, "i", int, , parseint(start) == *val);
LISTASSOC(listassoc=f, "f", float, , parsefloat(start) == *val);
LISTASSOC(listassoc=s, "s", char, int len = (int)strlen(val), int(end-start) == len && !memcmp(start, val, len));

void looplist(ident *id, const char *list, const uint *body)
{
    if(id->type!=ID_ALIAS) return;
    identstack stack;
    int n = 0;
    lockstr locked(list);
    for(const char *s = list, *start, *end, *qstart; parselist(s, start, end, qstart); n++)
    {
        setiter(*id, listelem(start, end, qstart), stack);
        execute(body);
        if(sandboxspent()) break;
    }
    if(n) poparg(*id);
}
COMMAND(IDF_SAFE, looplist, "rse");

void loopsublist(ident *id, const char *list, int *skip, int *count, const uint *body)
{
    if(id->type!=ID_ALIAS) return;
    identstack stack;
    int n = 0, offset = max(*skip, 0), len = *count < 0 ? INT_MAX : offset + *count;
    lockstr locked(list);
    for(const char *s = list, *start, *end, *qstart; parselist(s, start, end, qstart) && n < len; n++) if(n >= offset)
    {
        setiter(*id, listelem(start, end, qstart), stack);
        execute(body);
        if(sandboxspent()) break;
    }
    if(n) poparg(*id);
}
COMMAND(IDF_SAFE, loopsublist, "rsiie");

void looplist2(ident *id, ident *id2, const char *list, const uint *body)
{
    if(id->type!=ID_ALIAS || id2->type!=ID_ALIAS) return;
    identstack stack, stack2;
    int n = 0;
    lockstr locked(list);
    for(const char *s = list, *start, *end, *qstart; parselist(s, start, end, qstart); n += 2)
    {
        setiter(*id, listelem(start, end, qstart), stack);
        setiter(*id2, parselist(s, start, end, qstart) ? listelem(start, end, qstart) : newstring(""), stack2);
        execute(body);
        if(sandboxspent()) break;
    }
    if(n) { poparg(*id); poparg(*id2); }
}
COMMAND(IDF_SAFE, looplist2, "rrse");

void looplist3(ident *id, ident *id2, ident *id3, const char *list, const uint *body)
{
    if(id->type!=ID_ALIAS || id2->type!=ID_ALIAS || id3->type!=ID_ALIAS) return;
    identstack stack, stack2, stack3;
    int n = 0;
    lockstr locked(list);
    for(const char *s = list, *start, *end, *qstart; parselist(s, start, end, qstart); n += 3)
    {
        setiter(*id, listelem(start, end, qstart), stack);
        setiter(*id2, parselist(s, start, end, qstart) ? listelem(start, end, qstart) : newstring(""), stack2);
        setiter(*id3, parselist(s, start, end, qstart) ? listelem(start, end, qstart) : newstring(""), stack3);
        execute(body);
        if(sandboxspent()) break;
    }
    if(n) { poparg(*id); poparg(*id2); poparg(*id3); }
}
COMMAND(IDF_SAFE, looplist3, "rrrse");

void looplist4(ident *id, ident *id2, ident *id3, ident *id4, const char *list, const uint *body)
{
    if(id->type!=ID_ALIAS || id2->type!=ID_ALIAS || id3->type!=ID_ALIAS || id4->type!=ID_ALIAS) return;
    identstack stack, stack2, stack3, stack4;
    int n = 0;
    lockstr locked(list);
    for(const char *s = list, *start, *end, *qstart; parselist(s, start, end, qstart); n += 4)
    {
        setiter(*id, listelem(start, end, qstart), stack);
        setiter(*id2, parselist(s, start, end, qstart) ? listelem(start, end, qstart) : newstring(""), stack2);
        setiter(*id3, parselist(s, start, end, qstart) ? listelem(start, end, qstart) : newstring(""), stack3);
        setiter(*id4, parselist(s, start, end, qstart) ? listelem(start, end, qstart) : newstring(""), stack4);
        execute(body);
        if(sandboxspent()) break;
    }
    if(n) { poparg(*id); poparg(*id2); poparg(*id3); poparg(*id4); }
}
COMMAND(IDF_SAFE, looplist4, "rrrrse");

void looplistn(ident *id, ident *id2, const char *list, const uint *body)
{
    if(id->type!=ID_ALIAS || id2->type!=ID_ALIAS) return;
    identstack stack, stack2;
    int n = 0;
    lockstr locked(list);
    for(const char *s = list, *start, *end, *qstart; parselist(s, start, end, qstart); n++)
    {
        setiter(*id, listelem(start, end, qstart), stack);
        setiter(*id2, n, stack2);
        execute(body);
        if(sandboxspent()) break;
    }
    if(n) { poparg(*id); poparg(*id2); }
}
COMMAND(IDF_SAFE, looplistn, "rrse");

void looplistconc(ident *id, ident *id2, const char *list, const uint *body, bool space)
{
    if(id->type!=ID_ALIAS) return;
    identstack stack, stack2;
    vector<char> r;
    int n = 0;
    lockstr locked(list);
    for(const char *s = list, *start, *end, *qstart; parselist(s, start, end, qstart); n++)
    {
        char *val = listelem(start, end, qstart);
        setiter(*id, val, stack);
        if(id2) setiter(*id2, n, stack2);

        if(n && space) r.add(' ');

        tagval v;
        executeret(body, v);
        const char *vstr = v.getstr();
        int len = strlen(vstr);
        r.put(vstr, len);
        freearg(v);
        if(sandboxspent()) break;
    }
    if(n)
    {
        poparg(*id);
        if(id2) poparg(*id2);
    }
    r.add('\0');
    commandret->setstr(r.disown());
}
ICOMMAND(IDF_SAFE, looplistconcat, "rse", (ident *id, char *list, uint *body), looplistconc(id, NULL, list, body, true));
ICOMMAND(IDF_SAFE, looplistconcatword, "rse", (ident *id, char *list, uint *body), looplistconc(id, NULL, list, body, false));
ICOMMAND(IDF_SAFE, looplistconcatn, "rrse", (ident *id, ident *id2, char *list, uint *body), looplistconc(id, id2, list, body, true));
ICOMMAND(IDF_SAFE, looplistconcatwordn, "rrse", (ident *id, ident *id2, char *list, uint *body), looplistconc(id, id2, list, body, false));

void listfilter(ident *id, const char *list, const uint *body)
{
    if(id->type!=ID_ALIAS) return;
    identstack stack;
    vector<char> r;
    int n = 0;
    lockstr locked(list);
    for(const char *s = list, *start, *end, *qstart, *qend; parselist(s, start, end, qstart, qend); n++)
    {
        char *val = newstring(start, end-start);
        setiter(*id, val, stack);

        if(executebool(body))
        {
            if(r.length()) r.add(' ');
            r.put(qstart, qend-qstart);
        }
        if(sandboxspent()) break;
    }
    if(n) poparg(*id);
    r.add('\0');
    commandret->setstr(r.disown());
}
COMMAND(IDF_SAFE, listfilter, "rse");

void listcount(ident *id, const char *list, const uint *body)
{
    if(id->type!=ID_ALIAS) return;
    identstack stack;
    int n = 0, r = 0;
    lockstr locked(list);
    for(const char *s = list, *start, *end; parselist(s, start, end); n++)
    {
        char *val = newstring(start, end-start);
        setiter(*id, val, stack);
        if(executebool(body)) r++;
        if(sandboxspent()) break;
    }
    if(n) poparg(*id);
    intret(r);
}
COMMAND(IDF_SAFE, listcount, "rse");

void prettylist(const char *s, const char *conj)
{
    vector<char> p;
    const char *start, *end, *qstart;
    for(int len = listlen(s), n = 0; parselist(s, start, end, qstart); n++)
    {
        if(*qstart == '"') p.advance(unescapestring(p.reserve(end - start + 1).buf, start, end));
        else p.put(start, end - start);
        if(n+1 < len)
        {
            if(len > 2 || !conj[0]) p.add(',');
            if(n+2 == len && conj[0])
            {
                p.add(' ');
                p.put(conj, strlen(conj));
            }
            p.add(' ');
        }
    }
    p.add('\0');
    commandret->setstr(p.disown());
}
COMMAND(IDF_SAFE, prettylist, "ss");

int listincludes(const char *list, const char *needle, int needlelen)
{
    int offset = 0;
    for(const char *s = list, *start, *end; parselist(s, start, end);)
    {
        int len = end - start;
        if(needlelen == len && !strncmp(needle, start, len)) return offset;
        offset++;
    }
    return -1;
}
ICOMMAND(IDF_SAFE, indexof, "ss", (char *list, char *elem), intret(listincludes(list, elem, strlen(elem))));

char *shrinklist(const char *list, const char *limit, int failover, bool invert)
{
    vector<char> p;
    for(const char *s = list, *start, *end, *qstart, *qend; parselist(s, start, end, qstart, qend);)
    {
        int inlist = listincludes(limit, start, end-start);
        if(invert ? inlist < 0 : inlist >= 0)
        {
            if(!p.empty()) p.add(' ');
            p.put(qstart, qend-qstart);
        }
    }
    if(failover && p.empty())
    {
        const char *all = "";
        switch(failover)
        {
            case 2: all = limit; break;
            case 1: default: all = list; break;
        }
        return newstring(all);
    }
    p.add('\0');
    return newstring(p.getbuf(), p.length()-1);
}
ICOMMAND(IDF_SAFE, shrinklist, "ssii", (char *s, char *t, int *n, int *v), commandret->setstr(shrinklist(s, t, *n, *v!=0)));

#define LISTMERGECMD(name, init, iter, filter, dir) \
    ICOMMAND(IDF_SAFE, name, "ss", (const char *list, const char *elems), \
    { \
        vector<char> p; \
        init; \
        for(const char *start, *end, *qstart, *qend; parselist(iter, start, end, qstart, qend);) \
        { \
            int len = end - start; \
            if(listincludes(filter, start, len) dir 0) \
            { \
                if(!p.empty()) p.add(' '); \
                p.put(qstart, qend-qstart); \
            } \
        } \
        p.add('\0'); \
        commandret->setstr(p.disown()); \
    })

LISTMERGECMD(listdel, , list, elems, <);
LISTMERGECMD(listintersect, , list, elems, >=);
LISTMERGECMD(listunion, p.put(list, strlen(list)), elems, list, <);

void listsplice(const char *s, const char *vals, int *skip, int *count)
{
    int offset = max(*skip, 0), len = max(*count, 0);
    const char *list = s, *start, *end, *qstart, *qend = s;
    loopi(offset) if(!parselist(s, start, end, qstart, qend)) break;
    vector<char> p;
    if(qend > list) p.put(list, qend-list);
    if(*vals)
    {
        if(!p.empty()) p.add(' ');
        p.put(vals, strlen(vals));
    }
    loopi(len) if(!parselist(s)) break;
    skiplist(s);
    switch(*s)
    {
        case '\0': case ')': case ']': break;
        default:
            if(!p.empty()) p.add(' ');
            p.put(s, strlen(s));
            break;
    }
    p.add('\0');
    commandret->setstr(p.disown());
}
COMMAND(IDF_SAFE, listsplice, "ssii");

ICOMMAND(0, listfiles, "ssi", (char *dir, char *ext, int *filter),
{
    if(*filter <= 0) *filter = LIST_ALL;

    vector<char *> files;
    listfiles(dir, ext[0] ? ext : NULL, files, *filter);

    vector<char> p;
    loopv(files)
    {
        if(i) p.add(' ');

        const char *str = escapestring(files[i]);
        while(*str) p.add(*(str++));
    }
    p.add('\0');

    commandret->setstr(p.disown());
});

ICOMMAND(0, loopfiles, "rssei", (ident *id, char *dir, char *ext, uint *body, int *filter),
{
    if(id->type!=ID_ALIAS) return;
    identstack stack;
    vector<char *> files;
    if(*filter <= 0) *filter = LIST_ALL;
    listfiles(dir, ext[0] ? ext : NULL, files, *filter);
    files.sort();
    files.uniquedeletearrays();
    loopv(files)
    {
        setiter(*id, files[i], stack);
        execute(body);
        if(sandboxspent()) break;
    }
    if(files.length()) poparg(*id);
});

void findfile_(char *name)
{
    string fname;
    copystring(fname, name);
    path(fname);
    intret(
#ifndef STANDALONE
        findzipfile(fname) ||
#endif
        fileexists(fname, "e") || findfile(fname, "e") ? 1 : 0
    );
}
COMMANDN(0, findfile, findfile_, "s");

ICOMMAND(0, filemodifystamp, "s", (char *name), intret(filemodifystamp(name)));

struct sortitem
{
    const char *str, *quotestart, *quoteend;

    int quotelength() const { return int(quoteend-quotestart); }
};

struct sortfun
{
    ident *x, *y;
    uint *body;

    bool operator()(const sortitem &xval, const sortitem &yval)
    {
        if(x->valtype != VAL_CSTR) x->valtype = VAL_CSTR;
        cleancode(*x);
        x->val.code = (const uint *)xval.str;
        if(y->valtype != VAL_CSTR) y->valtype = VAL_CSTR;
        cleancode(*y);
        y->val.code = (const uint *)yval.str;
        return executebool(body);
    }
};

void sortlist(char *list, ident *x, ident *y, uint *body, uint *unique)
{
    if(x == y || x->type != ID_ALIAS || y->type != ID_ALIAS) return;

    vector<sortitem> items;
    int clen = strlen(list), total = 0;
    char *cstr = newstring(list, clen);
    const char *curlist = list, *start, *end, *quotestart, *quoteend;
    while(parselist(curlist, start, end, quotestart, quoteend))
    {
        cstr[end - list] = '\0';
        sortitem item = { &cstr[start - list], quotestart, quoteend };
        items.add(item);
        total += item.quotelength();
    }

    if(items.empty())
    {
        commandret->setstr(cstr);
        return;
    }

    lockstr locked(list);
    identstack xstack, ystack;
    pusharg(*x, nullval, xstack); x->flags &= ~IDF_UNKNOWN;
    pusharg(*y, nullval, ystack); y->flags &= ~IDF_UNKNOWN;

    int totalunique = total, numunique = items.length();
    if(body)
    {
        sortfun f = { x, y, body };
        items.sort(f);
        if((*unique&CODE_OP_MASK) != CODE_EXIT)
        {
            f.body = unique;
            totalunique = items[0].quotelength();
            numunique = 1;
            for(int i = 1; i < items.length(); i++)
            {
                sortitem &item = items[i];
                if(f(items[i-1], item)) item.quotestart = NULL;
                else { totalunique += item.quotelength(); numunique++; }
            }
        }
    }
    else
    {
        sortfun f = { x, y, unique };
        totalunique = items[0].quotelength();
        numunique = 1;
        for(int i = 1; i < items.length(); i++)
        {
            sortitem &item = items[i];
            loopj(i)
            {
                sortitem &prev = items[j];
                if(prev.quotestart && f(item, prev)) { item.quotestart = NULL; break; }
            }
            if(item.quotestart) { totalunique += item.quotelength(); numunique++; }
        }
    }

    poparg(*x);
    poparg(*y);

    char *sorted = cstr;
    int sortedlen = totalunique + max(numunique - 1, 0);
    if(clen < sortedlen)
    {
        delete[] cstr;
        sorted = newstring(sortedlen);
    }

    int offset = 0;
    loopv(items)
    {
        sortitem &item = items[i];
        if(!item.quotestart) continue;
        int len = item.quotelength();
        if(i) sorted[offset++] = ' ';
        memcpy(&sorted[offset], item.quotestart, len);
        offset += len;
    }
    sorted[offset] = '\0';

    commandret->setstr(sorted);
}
COMMAND(IDF_SAFE, sortlist, "srree");
ICOMMAND(IDF_SAFE, uniquelist, "srre", (char *list, ident *x, ident *y, uint *body), sortlist(list, x, y, NULL, body));

ICOMMANDV(IDF_SAFE, true, 1);
ICOMMANDV(IDF_SAFE, false, 0);

#define MATHCMD(name, fmt, type, op, initval, unaryop) \
    ICOMMANDS(IDF_SAFE, name, #fmt "1V", (tagval *args, int numargs), \
    { \
        type val; \
        if(numargs >= 2) \
        { \
            val = args[0].fmt; \
            type val2 = args[1].fmt; \
            op; \
            for(int i = 2; i < numargs; i++) { val2 = args[i].fmt; op; } \
        } \
        else { val = numargs > 0 ? args[0].fmt : initval; unaryop; } \
        type##ret(val); \
    })
#define MATHICMDN(name, op, initval, unaryop) MATHCMD(#name, i, int, val = val op val2, initval, unaryop)
#define MATHICMD(name, initval, unaryop) MATHICMDN(name, name, initval, unaryop)
#define MATHFCMDN(name, op, initval, unaryop) MATHCMD(#name "f", f, float, val = val op val2, initval, unaryop)
#define MATHFCMD(name, initval, unaryop) MATHFCMDN(name, name, initval, unaryop)

#define CMPCMD(name, fmt, type, op) \
    ICOMMANDS(IDF_SAFE, name, #fmt "1V", (tagval *args, int numargs), \
    { \
        bool val; \
        if(numargs >= 2) \
        { \
            val = args[0].fmt op args[1].fmt; \
            for(int i = 2; i < numargs && val; i++) val = args[i-1].fmt op args[i].fmt; \
        } \
        else val = (numargs > 0 ? args[0].fmt : 0) op 0; \
        intret(int(val)); \
    })
#define CMPICMDN(name, op) CMPCMD(#name, i, int, op)
#define CMPICMD(name) CMPICMDN(name, name)
#define CMPFCMDN(name, op) CMPCMD(#name "f", f, float, op)
#define CMPFCMD(name) CMPFCMDN(name, name)

MATHICMD(+, 0, );
MATHICMD(*, 1, );
MATHICMD(-, 0, val = -val);
MATHICMDN(add, +, 0, );
MATHICMDN(mul, *, 1, );
MATHICMDN(sub, -, 0, val = -val);
CMPICMDN(=, ==);
CMPICMD(!=);
CMPICMD(<);
CMPICMD(>);
CMPICMD(<=);
CMPICMD(>=);
MATHICMD(^, 0, val = ~val);
MATHICMDN(~, ^, 0, val = ~val);
MATHICMD(&, 0, );
MATHICMD(|, 0, );
MATHICMD(^~, 0, );
MATHICMD(&~, 0, );
MATHICMD(|~, 0, );
MATHCMD("<<", i, int, val = val2 < 32 ? val << max(val2, 0) : 0, 0, );
MATHCMD(">>", i, int, val >>= clamp(val2, 0, 31), 0, );

MATHFCMD(+, 0, );
MATHFCMD(*, 1, );
MATHFCMD(-, 0, val = -val);
MATHFCMDN(add, +, 0, );
MATHFCMDN(mul, *, 1, );
MATHFCMDN(sub, -, 0, val = -val);
CMPFCMDN(=, ==);
CMPFCMD(!=);
CMPFCMD(<);
CMPFCMD(>);
CMPFCMD(<=);
CMPFCMD(>=);

ICOMMANDK(IDF_SAFE, !, ID_NOT, "t", (tagval *a), intret(getbool(*a) ? 0 : 1));
ICOMMANDK(IDF_SAFE, &&, ID_AND, "E1V", (tagval *args, int numargs),
{
    if(!numargs) intret(1);
    else loopi(numargs)
    {
        if(i) freearg(*commandret);
        if(args[i].type == VAL_CODE) executeret(args[i].code, *commandret);
        else *commandret = args[i];
        if(!getbool(*commandret)) break;
    }
});
ICOMMANDK(IDF_SAFE, ||, ID_OR, "E1V", (tagval *args, int numargs),
{
    if(!numargs) intret(0);
    else loopi(numargs)
    {
        if(i) freearg(*commandret);
        if(args[i].type == VAL_CODE) executeret(args[i].code, *commandret);
        else *commandret = args[i];
        if(getbool(*commandret)) break;
    }
});


#define DIVCMD(name, fmt, type, op) MATHCMD(#name, fmt, type, { if(val2) op; else val = 0; }, 0, )

DIVCMD(div, i, int, val /= val2);
DIVCMD(mod, i, int, val %= val2);
DIVCMD(divf, f, float, val /= val2);
DIVCMD(modf, f, float, val = fmod(val, val2));
MATHCMD("pow", f, float, val = pow(val, val2), 0, );

ICOMMAND(IDF_SAFE, sin, "f", (float *a), floatret(sin(*a*RAD)));
ICOMMAND(IDF_SAFE, cos, "f", (float *a), floatret(cos(*a*RAD)));
ICOMMAND(IDF_SAFE, tan, "f", (float *a), floatret(tan(*a*RAD)));
ICOMMAND(IDF_SAFE, asin, "f", (float *a), floatret(asin(*a)/RAD));
ICOMMAND(IDF_SAFE, acos, "f", (float *a), floatret(acos(*a)/RAD));
ICOMMAND(IDF_SAFE, atan, "f", (float *a), floatret(atan(*a)/RAD));
ICOMMAND(IDF_SAFE, atan2, "ff", (float *y, float *x), floatret(atan2(*y, *x)/RAD));
ICOMMAND(IDF_SAFE, sqrt, "f", (float *a), floatret(sqrt(*a)));
ICOMMAND(IDF_SAFE, loge, "f", (float *a), floatret(log(*a)));
ICOMMAND(IDF_SAFE, log2, "f", (float *a), floatret(log(*a)/M_LN2));
ICOMMAND(IDF_SAFE, log10, "f", (float *a), floatret(log10(*a)));
ICOMMAND(IDF_SAFE, exp, "f", (float *a), floatret(exp(*a)));

#define MINMAXCMD(name, fmt, type, op) \
    ICOMMAND(IDF_SAFE, name, #fmt "1V", (tagval *args, int numargs), \
    { \
        type val = numargs > 0 ? args[0].fmt : 0; \
        for(int i = 1; i < numargs; i++) val = op(val, args[i].fmt); \
        type##ret(val); \
    })

MINMAXCMD(min, i, int, min);
MINMAXCMD(max, i, int, max);
MINMAXCMD(minf, f, float, min);
MINMAXCMD(maxf, f, float, max);

#define CLAMPCMD(name, fmt, type, op) \
    ICOMMAND(IDF_SAFE, name, #fmt "1V", (tagval *args, int numargs), \
    { \
        type val = numargs > 0 ? args[0].fmt : 0; \
        if(numargs >= 2) val = op(val, args[1].fmt, args[2].fmt); \
        else if(numargs >= 1) val = op(val, type(0), args[1].fmt); \
        type##ret(val); \
    })

CLAMPCMD(clamp, i, int, clamp);
CLAMPCMD(clampf, f, float, clamp);

ICOMMAND(IDF_SAFE, bitscan, "i", (int *n), intret(bitscan(*n)));

ICOMMAND(IDF_SAFE, abs, "i", (int *n), intret(abs(*n)));
ICOMMAND(IDF_SAFE, absf, "f", (float *n), floatret(fabs(*n)));
ICOMMAND(IDF_SAFE, precf, "fi", (float *a, int *b),
{
    defformatstring(format, "%%.%df", max(*b, 0));
    defformatstring(retval, format, *a);
    result(retval);
});

#define LISTAVGCOMMAND(name, type) \
    ICOMMAND(IDF_SAFE, name, "V", (tagval *args, int numargs), \
    { \
        type val = 0; \
        loopi(numargs) val += args[i].get##type(); \
        if(numargs > 0) val /= type(numargs); \
        type##ret(val); \
    });

LISTAVGCOMMAND(listavg, int);
LISTAVGCOMMAND(listavgf, float);

ICOMMAND(IDF_SAFE, toint, "f", (float *n), intret(int(*n)));
ICOMMAND(IDF_SAFE, floor, "f", (float *n), intret(floor(*n)));
ICOMMAND(IDF_SAFE, ceil, "f", (float *n), intret(ceil(*n)));
ICOMMAND(IDF_SAFE, floorf, "f", (float *n), floatret(floor(*n)));
ICOMMAND(IDF_SAFE, ceilf, "f", (float *n), floatret(ceil(*n)));
ICOMMAND(IDF_SAFE, round, "ff", (float *n, float *k),
{
    double step = *k;
    double r = *n;
    if(step > 0)
    {
        r += step * (r < 0 ? -0.5 : 0.5);
        r -= fmod(r, step);
    }
    else r = r < 0 ? ceil(r - 0.5) : floor(r + 0.5);
    floatret(float(r));
});

ICOMMAND(IDF_SAFE, cond, "ee2V", (tagval *args, int numargs),
{
    for(int i = 0; i < numargs; i += 2)
    {
        if(i+1 < numargs)
        {
            if(executebool(args[i].code))
            {
                executeret(args[i+1].code, *commandret);
                break;
            }
        }
        else
        {
            executeret(args[i].code, *commandret);
            break;
        }
    }
});

#define CASECOMMAND(name, fmt, type, acc, compare) \
    ICOMMAND(IDF_SAFE, name, fmt "te2V", (tagval *args, int numargs), \
    { \
        type val = acc; \
        int i; \
        for(i = 1; i+1 < numargs; i += 2) \
        { \
            if(compare) \
            { \
                executeret(args[i+1].code, *commandret); \
                return; \
            } \
        } \
    })
CASECOMMAND(case, "i", int, args[0].getint(), args[i].type == VAL_NULL || args[i].getint() == val);
CASECOMMAND(casef, "f", float, args[0].getfloat(), args[i].type == VAL_NULL || args[i].getfloat() == val);
CASECOMMAND(cases, "s", const char *, args[0].getstr(), args[i].type == VAL_NULL || !strcmp(args[i].getstr(), val));
CASECOMMAND(cases~, "s", const char *, args[0].getstr(), args[i].type == VAL_NULL || cubecaseequal(args[i].getstr(), val));

ICOMMAND(IDF_SAFE, caseif, "te2V", (tagval *args, int numargs),
{
    for(int i = 0; i+1 < numargs; i += 2)
    {
        bool compare = false;
        switch(args[i].type)
        {
            case VAL_NULL: compare = true; break;
            case VAL_INT: compare = args[i].getint() != 0; break;
            case VAL_FLOAT: compare = args[i].getfloat() != 0; break;
            case VAL_CODE: compare = executebool(args[i].code); break;
            default: compare = executebool(args[i].getstr()); break;
        }
        if(compare)
        {
            executeret(args[i+1].code, *commandret);
            return;
        }
    }
});

ICOMMAND(IDF_SAFE, doif, "te2V", (tagval *args, int numargs),
{
    for(int i = 0; i+1 < numargs; i += 2)
    {
        bool compare = false;
        switch(args[i].type)
        {
            case VAL_NULL: compare = true; break;
            case VAL_INT: compare = args[i].getint() != 0; break;
            case VAL_FLOAT: compare = args[i].getfloat() != 0; break;
            case VAL_CODE: compare = executebool(args[i].code); break;
            default: compare = executebool(args[i].getstr()); break;
        }
        if(compare) executeret(args[i+1].code, *commandret);
    }
});

ICOMMAND(IDF_SAFE, rnd, "ii", (int *a, int *b), intret(*a - *b > 0 ? rnd(*a - *b) + *b : *b));
ICOMMAND(IDF_SAFE, rndstr, "i", (int *len),
{
    int n = clamp(*len, 0, 10000);
    char *s = newstring(n);
    for(int i = 0; i < n;)
    {
        uint r = randomMT();
        for(int j = min(i + 4, n); i < j; i++)
        {
            s[i] = (r%255) + 1;
            r /= 255;
        }
    }
    s[n] = '\0';
    stringret(s);
});

ICOMMAND(IDF_SAFE, tohex, "ii", (int *n, int *p),
{
    const int len = 20;
    char *buf = newstring(len);
    nformatstring(buf, len, "0x%.*X", max(*p, 1), *n);
    stringret(buf);
});

ICOMMAND(IDF_SAFE, echo, "C", (char *s), conoutf(colourwhite, "%s", s));
ICOMMAND(IDF_SAFE, echocolour, "iC", (int *c, char *s), conoutf(*c, "%s", s));
ICOMMAND(IDF_SAFE, error, "C", (char *s), conoutf(colourred, "%s", s));
ICOMMAND(IDF_SAFE, eventf, "iC", (int *c, char *s), eventf(*c, "%s", s));

#define CMPSCMD(func, name, op) \
    ICOMMAND(IDF_SAFE, name, "s1V", (tagval *args, int numargs), \
    { \
        bool val = false; \
        if(numargs >= 2) \
        { \
            val = func(args[0].s, args[1].s) op 0; \
            for(int i = 2; i < numargs && val; i++) val = func(args[i-1].s, args[i].s) op 0; \
        } \
        else val = (numargs > 0 ? args[0].s[0] : 0) op 0; \
        intret(val ? 1 : 0); \
    })

CMPSCMD(strcmp, strcmp, ==);
CMPSCMD(strcmp, =s, ==);
CMPSCMD(strcmp, !=s, !=);
CMPSCMD(strcmp, <s, <);
CMPSCMD(strcmp, >s, >);
CMPSCMD(strcmp, <=s, <=);
CMPSCMD(strcmp, >=s, >=);

CMPSCMD(cubecasecmp, strcasecmp, ==);
CMPSCMD(cubecasecmp, ~=s, ==);
CMPSCMD(cubecasecmp, !~=s, !=);
CMPSCMD(cubecasecmp, <~s, <);
CMPSCMD(cubecasecmp, >~s, >);
CMPSCMD(cubecasecmp, <~=s, <=);
CMPSCMD(cubecasecmp, >~=s, >=);

#define CMPSNCMD(func, name, op) \
    ICOMMAND(IDF_SAFE, name, "s1V", (tagval *args, int numargs), \
    { \
        bool val = false; \
        if(numargs >= 3) \
        { \
            int last = numargs-1; \
            val = func(args[0].s, args[1].s, args[last].getint()) op 0; \
            for(int i = 3; i < last && val; i++) val = func(args[i-1].s, args[i].s, args[last].getint()) op 0; \
        } \
        else val = (numargs > 0 ? args[0].s[0] : 0) op 0; \
        intret(val ? 1 : 0); \
    })

CMPSNCMD(strncmp, strncmp, ==);
CMPSNCMD(strncmp, =sn, ==);
CMPSNCMD(strncmp, !=sn, !=);
CMPSNCMD(strncmp, <sn, <);
CMPSNCMD(strncmp, >sn, >);
CMPSNCMD(strncmp, <=sn, <=);
CMPSNCMD(strncmp, >=sn, >=);

CMPSNCMD(cubecasecmp, strncasecmp, ==);
CMPSNCMD(cubecasecmp, ~=sn, ==);
CMPSNCMD(cubecasecmp, !~=sn, !=);
CMPSNCMD(cubecasecmp, <~sn, <);
CMPSNCMD(cubecasecmp, >~sn, >);
CMPSNCMD(cubecasecmp, <~=sn, <=);
CMPSNCMD(cubecasecmp, >~=sn, >=);

ICOMMAND(IDF_SAFE, strstr, "ss", (char *a, char *b), { char *s = strstr(a, b); intret(s ? s-a : -1); });
ICOMMAND(IDF_SAFE, strrstr, "ss", (char *a, char *b),
{
    if(!b[0]) intret(strlen(a));
    else
    {
        char *last = NULL;
        for(char *cur = a; char *s = strstr(cur, b); last = s, cur = s+1);
        intret(last ? last-a : -1);
    }
});
ICOMMAND(IDF_SAFE, strcasestr, "ss", (char *a, char *b), { char *s = cubecasefind(a, b); intret(s ? s-a : -1); });
ICOMMAND(IDF_SAFE, strmatch, "ss", (char *a, char *b), { intret(cubematchstr(a, b) ? 1 : 0); });
ICOMMAND(IDF_SAFE, strcasematch, "ss", (char *a, char *b), { intret(cubematchstr(a, b, true) ? 1 : 0); });
ICOMMAND(IDF_SAFE, strpattern, "ss", (char *a, char *b), { intret(cubepattern(a, b)); });
ICOMMAND(IDF_SAFE, strcasepattern, "ss", (char *a, char *b), { intret(cubepattern(a, b, true)); });
ICOMMAND(IDF_SAFE, strregex, "ss", (char *a, char *b), { intret(cuberegex(a, b) ? 1 : 0); });
ICOMMAND(IDF_SAFE, strcaseregex, "ss", (char *a, char *b), { intret(cuberegex(a, b, true) ? 1 : 0); });
ICOMMAND(IDF_SAFE, strprefix, "ss", (char *a, char *b), { size_t n = strlen(b); intret(!strncmp(a, b, n) ? 1 : 0); });
ICOMMAND(IDF_SAFE, strcaseprefix, "ss", (char *a, char *b), { size_t n = strlen(b); intret(!cubecasecmp(a, b, n) ? 1 : 0); });
ICOMMAND(IDF_SAFE, strsuffix, "ss", (char *a, char *b), { size_t al = strlen(a); size_t bl = strlen(b); intret(al >= bl && !strcmp(a + al - bl, b) ? 1 : 0); });
ICOMMAND(IDF_SAFE, strcasesuffix, "ss", (char *a, char *b), { size_t al = strlen(a); size_t bl = strlen(b); intret(al >= bl && !cubecasecmp(a + al - bl, b) ? 1 : 0); });
ICOMMAND(IDF_SAFE, ipmatch, "ss", (char *ip, char *cidr),
{
    if(!*ip || !*cidr || (!isdigit(uchar(*cidr)) && *cidr != '*')) { intret(0); return; }
    ENetAddress addr;
    addr.host = ENET_HOST_ANY;
    addr.port = 0;
    if(enet_address_set_host_ip(&addr, ip) < 0) { intret(0); return; }
    ipmask m;
    m.parse(cidr);
    if(!m.mask && !strchr(cidr, '/')) { intret(0); return; }
    intret(m.check(addr.host) ? 1 : 0);
});

ICOMMAND(IDF_SAFE, strlen, "s", (char *s), intret(strlen(s)));
ICOMMAND(IDF_SAFE, strcode, "si", (char *s, int *i), intret(*i > 0 ? (memchr(s, 0, *i) ? 0 : uchar(s[*i])) : uchar(s[0])));
ICOMMAND(IDF_SAFE, codestr, "i", (int *i), { char *s = newstring(1); s[0] = char(*i); s[1] = '\0'; stringret(s); });
ICOMMAND(IDF_SAFE, struni, "si", (char *s, int *i), intret(*i > 0 ? (memchr(s, 0, *i) ? 0 : cube2uni(s[*i])) : cube2uni(s[0])));
ICOMMAND(IDF_SAFE, unistr, "i", (int *i), { char *s = newstring(1); s[0] = uni2cube(*i); s[1] = '\0'; stringret(s); });

ICOMMAND(IDF_SAFE, strpbrk, "ssi", (char *str, char *chars, int *begin),
{
    if(*begin < 0 || *begin >= int(strlen(str))) intret(-1);
    else
    {
        char *c = strpbrk(&str[*begin], chars);
        intret(c ? c - str : -1);
    }
});

// Function to check if all characters are preset in a string
ICOMMAND(IDF_SAFE, strhaschars, "ss", (char *str, char *chars),
{
    bool haschars = true;
    int len = strlen(chars);

    loopi(len)
    {
        if(!strchr(str, chars[i]))
        {
            haschars = false;
            break;
        }
    }
    intret(haschars ? 1 : 0);
});

int naturalsort(const char *a, const char *b)
{
    for(;;)
    {
        int ac = *a, bc = *b;
        if(!ac) return bc ? -1 : 0;
        else if(!bc) return 1;
        else if(isdigit(ac) && isdigit(bc))
        {
            while(*a == '0') a++;
            while(*b == '0') b++;
            const char *a0 = a, *b0 = b;
            while(isdigit(*a)) a++;
            while(isdigit(*b)) b++;
            int alen = a - a0, blen = b - b0;
            if(alen != blen) return alen - blen;
            int n = memcmp(a0, b0, alen);
            if(n < 0) return -1;
            else if(n > 0) return 1;
        }
        else if(ac != bc) return ac - bc;
        else { ++a; ++b; }
    }
}
ICOMMAND(IDF_SAFE, naturalsort, "ss", (char *a, char *b), intret(naturalsort(a,b)<=0));

#define STRMAPCOMMAND(name, map) \
    ICOMMAND(IDF_SAFE, name, "s", (char *s), \
    { \
        int len = strlen(s); \
        char *m = newstring(len); \
        loopi(len) m[i] = map(s[i]); \
        m[len] = '\0'; \
        stringret(m); \
    })

STRMAPCOMMAND(strlower, cubelower);
STRMAPCOMMAND(strupper, cubeupper);

char *strreplace(const char *s, const char *oldval, const char *newval, const char *newval2, bool docase)
{
    vector<char> buf;

    int oldlen = strlen(oldval);
    if(!oldlen) return newstring(s);
    for(int i = 0;; i++)
    {
        const char *found = docase ? cubecasefind(s, oldval) : strstr(s, oldval);
        if(found)
        {
            while(s < found) buf.add(*s++);
            for(const char *n = i&1 ? newval2 : newval; *n; n++) buf.add(*n);
            s = found + oldlen;
        }
        else
        {
            while(*s) buf.add(*s++);
            buf.add('\0');
            return newstring(buf.getbuf(), buf.length());
        }
    }
}

ICOMMAND(IDF_SAFE, strreplace, "ssss", (char *s, char *o, char *n, char *n2), commandret->setstr(strreplace(s, o, n, n2[0] ? n2 : n, false)));
ICOMMAND(IDF_SAFE, strcasereplace, "ssss", (char *s, char *o, char *n, char *n2), commandret->setstr(strreplace(s, o, n, n2[0] ? n2 : n, true)));

void strsplice(const char *s, const char *vals, int *skip, int *count)
{
    int slen = strlen(s), vlen = strlen(vals),
        offset = clamp(*skip, 0, slen),
        len = clamp(*count, 0, slen - offset);
    char *p = newstring(slen - len + vlen);
    if(offset) memcpy(p, s, offset);
    if(vlen) memcpy(&p[offset], vals, vlen);
    if(offset + len < slen) memcpy(&p[offset + vlen], &s[offset + len], slen - (offset + len));
    p[slen - len + vlen] = '\0';
    commandret->setstr(p);
}
COMMAND(IDF_SAFE, strsplice, "ssii");

struct eventcallback
{
    int event, flags;
    ident *callback;
};
vector<eventcallback> eventcallbacks;

ICOMMAND(IDF_SAFE, onevent, "ir", (int *event, ident *callback),
{
    if(callback->type != ID_ALIAS) return;

    // Check if callback is already registered
    loopv(eventcallbacks)
    {
        eventcallback &ec = eventcallbacks[i];
        if(ec.callback == callback && ec.event == *event) return;
    }

    eventcallback &ec = eventcallbacks.add();
    ec.event = *event;
    ec.flags = identflags;
    ec.callback = callback;
});

ICOMMAND(IDF_SAFE, remcallback, "ir", (int *event, ident *callback),
{
    if(callback->type != ID_ALIAS) return;

    loopv(eventcallbacks)
    {
        eventcallback &ec = eventcallbacks[i];
        if(ec.event == *event && ec.callback == callback)
        {
            eventcallbacks.remove(i);
            return;
        }
    }
});

// whether a relative path lands in temp/, where downloaded content lives, however it is spelt: "./temp/x", "Temp\\x", "temp./x" or behind an image's <flags>
bool intempdir(const char *name)
{
    string s;
    if(strlen(name) >= sizeof(s)) return true; // too long to check whole, so it counts as there
    copystring(s, name);
    path(s);
    for(const char *p = s; *p;)
    {
        while(*p == '<') { const char *e = strchr(p, '>'); if(!e) break; p = e+1; }
        for(;;) // as ".//temp" is still temp/ below the home directory
        {
            if(*p == PATHDIV) p++;
            else if(*p == '.' && p[1] == PATHDIV) p += 2;
            else break;
        }
        if(!strncasecmp(p, "temp", 4))
        {
            const char *e = p+4;
            while(*e == '.' || *e == ' ') e++; // Windows drops these from the end of a folder's name
            if(!*e || *e == PATHDIV || *e == '&') return true;
        }
        p = strchr(p, '&');
        if(!p) break;
        p++;
    }
    return false;
}

// a file the engine loads for Map script, such as a model's config, can't be downloaded content or outside the game's folders
bool sandboxpath(const char *name)
{
    if(!name || !*name) return true;
    if(name[0] == '/' || name[0] == '\\' || (name[0] && name[1] == ':')) return false;
    if(intempdir(name)) return false;
    return !strstr(name, "..");
}

void clearmapcallbacks()
{
    loopvrev(eventcallbacks) if(eventcallbacks[i].flags&IDF_MAP || eventcallbacks[i].callback->flags&IDF_MAP) eventcallbacks.remove(i);
}

void triggereventcallbacks(int event)
{
    scriptscope scope(SCRIPT_EVENT, event >= 0 && event < CMD_EVENT_MAX ? CMD_EVENT_STR[event] : "unknown");
    loopv(eventcallbacks)
    {
        eventcallback &ec = eventcallbacks[i];
        if(ec.event >= 0 && ec.event != event) continue;

        int oldflags = identflags;
        identflags = ec.flags;
        tagval v;
        v.setint(event);
        execute(ec.callback, &v, 1);
        identflags = oldflags;
    }
}

struct sleepcmd
{
    int delay, millis, flags;
    bool real;
    char *command;
    scriptorigin from; // what scheduled it, past any timers in between
};
vector<sleepcmd> sleepcmds;

// names a kept script origin refers to, which have to outlive the window or file they came from
static const char *internorigin(const char *name)
{
    if(!name) return NULL;
    static hashtable<const char *, const char *> names;
    const char **found = names.access(name);
    if(found) return *found;
    char *s = newstring(name);
    names[s] = s;
    return s;
}

// real timers count totalmillis, which keeps running while paused and ignores gamespeed
void addsleep(int *msec, char *cmd, int *real)
{
    sleepcmd &s = sleepcmds.add();
    s.delay = max(*msec, 1);
    s.real = *real != 0;
    s.millis = s.real ? totalmillis : lastmillis;
    s.command = newstring(cmd);
    s.flags = identflags;
    const scriptorigin *o = curscriptorigin;
    while(o && o->type == SCRIPT_TIMER) o = o->from;
    s.from.type = o ? o->type : SCRIPT_NONE;
    s.from.name = o ? internorigin(o->name) : NULL;
    s.from.action = o ? internorigin(o->action) : NULL;
    s.from.from = NULL;
}

ICOMMAND(IDF_SAFE, sleep, "isi", (int *a, char *b, int *c), addsleep(a, b, c));

void checksleep()
{
    loopv(sleepcmds)
    {
        sleepcmd &s = sleepcmds[i];
        if((s.real ? totalmillis : lastmillis) - s.millis >= s.delay)
        {
            char *cmd = s.command; // execute might create more sleep commands
            s.command = NULL;
            scriptorigin from = s.from;
            int oldflags = identflags;
            identflags = s.flags;
            bool spent = false;
            {
                scriptscope scope(SCRIPT_TIMER, NULL, NULL, from.type != SCRIPT_NONE ? &from : NULL);
                // a map's timer has steps of its own, and one that uses them up stops all the map's timers, as one can start itself again each frame
                if((identflags&(IDF_MAP|IDF_LIFTED)) == IDF_MAP)
                {
                    sandboxscope budget(SANDBOX_STEPS);
                    execute(cmd);
                    spent = budget.spent();
                }
                else execute(cmd);
            }
            identflags = oldflags;
            delete[] cmd;
            if(spent)
            {
                conoutf(colourorange, "Sandbox: a Map script timer used up its steps, so the map's timers are stopped until the map loads");
                clearsleep(true);
                return;
            }
            if(sleepcmds.inrange(i) && !sleepcmds[i].command) sleepcmds.remove(i--);
        }
    }
}

void clearsleep(bool clearmapdefs)
{
    int len = 0;
    loopv(sleepcmds) if(sleepcmds[i].command)
    {
        if(!clearmapdefs || sleepcmds[i].flags&IDF_MAP)
            delete[] sleepcmds[i].command;
        else sleepcmds[len++] = sleepcmds[i];
    }
    sleepcmds.shrink(len);
}

ICOMMAND(IDF_SAFE, clearsleep, "i", (int *mapdefs), clearsleep(*mapdefs!=0 || identflags&IDF_MAP));
ICOMMAND(0, exists, "ss", (char *a, char *b), intret(fileexists(a, *b ? b : "r")));

void getvariable(int num)
{
    static vector<ident *> ids;
    static int lastupdate = 0;
    if(ids.empty() || !lastupdate || totalmillis-lastupdate >= 60000)
    {
        ids.setsize(0);
        enumerate(idents, ident, id, ids.add(&id));
        lastupdate = totalmillis;
        ids.sortname();
    }
    string text;
    num--;
    if(ids.inrange(num)) formatstring(text, "%s", ids[num]->name);
    else formatstring(text, "%d", ids.length());
    result(text);
}
ICOMMAND(0, getvariable, "i", (int *n), getvariable(*n));

static bool varchanged(ident &id)
{
    switch(id.type)
    {
        case ID_VAR: return *id.storage.i != id.def.i;
        case ID_FVAR: return *id.storage.f != id.def.f;
        case ID_SVAR: return strcmp(*id.storage.s, id.def.s) != 0;
        default: return false;
    }
}

void getvarinfo(int n, int types, int notypes, int flags, int noflags, char *str, int searchtype, bool changed)
{
    static vector<ident *> ids[2];
    static int lastupdate = 0, lasttypes = 0, lastnotypes = 0, lastflags = 0, lastnoflags = 0, curids = 0;
    static bool lastchanged = false;
    bool rebuilt = false;
    // values change while listing only changed ones, so recheck them on each count query
    if(ids[0].empty() || !lastupdate || types != lasttypes || notypes != lastnotypes || flags != lastflags || noflags != lastnoflags || changed != lastchanged || (changed && n < 0) || totalmillis-lastupdate >= 60000)
    {
        loopi(2) ids[i].setsize(0);
        enumerate(idents, ident, id, if((!types || (1<<id.type)&types) && (!notypes || !((1<<id.type)&notypes)) && (!flags || id.flags&flags) && (!noflags || !(id.flags&noflags)) && (!changed || varchanged(id))) ids[0].add(&id));
        lastupdate = totalmillis;
        lasttypes = types;
        lastnotypes = notypes;
        lastflags = flags;
        lastnoflags = noflags;
        lastchanged = changed;
        ids[0].sortname();
        rebuilt = true;
    }
    if(str && *str)
    {
        static char *laststr = NULL;
        if(rebuilt || ids[1].empty() || !laststr || strcmp(str, laststr))
        {
            ids[1].setsize(0);
            loopv(ids[0]) switch(searchtype)
            {
                case 0: default:
                    if(strstr(ids[0][i]->name, str)) ids[1].add(ids[0][i]);
                    break;
                case 1:
                    if(cubecasefind(ids[0][i]->name, str)) ids[1].add(ids[0][i]);
                    break;
                case 2:
                    if(cubematchstr(ids[0][i]->name, str)) ids[1].add(ids[0][i]);
                    break;
                case 3:
                    if(cubematchstr(ids[0][i]->name, str, true)) ids[1].add(ids[0][i]);
                    break;
                case 4:
                    if(cubepattern(ids[0][i]->name, str)) ids[1].add(ids[0][i]);
                    break;
                case 5:
                    if(cubepattern(ids[0][i]->name, str, true)) ids[1].add(ids[0][i]);
                    break;
            }
            if(laststr) DELETEA(laststr);
            laststr = newstring(str);
        }
        curids = 1;
    }
    else curids = 0;
    if(n < 0) intret(ids[curids].length());
    else if(ids[curids].inrange(n)) result(ids[curids][n]->name);
}

ICOMMAND(0, getvarinfo, "biiiisii", (int *n, int *w, int *x, int *t, int *o, char *s, int *r, int *c), getvarinfo(*n, *w, *x, *t, *o, s, *r, *c!=0));

void hexcolour(int *n)
{
    defformatstring(s, *n >= 0 && uint(*n) <= 0xFFFFFFFFU ? (*n <= 0xFFFFFF ? "0x%.6X" : "0x%.8X") : "%d", *n);
    result(s);
}
COMMAND(IDF_SAFE, hexcolour, "i");

void genkey(char *s)
{
    vector<char> privkey, pubkey;
    genprivkey(s, privkey, pubkey);
    defformatstring(keybuf, "%s %s", privkey.getbuf(), pubkey.getbuf());
    result(keybuf);
}
COMMAND(0, genkey, "s");

bool hasflag(const char *flags, char f)
{
    for(const char *c = flags; *c; c++)
        if(*c == f) return true;
    return false;
}
ICOMMAND(IDF_SAFE, hasflag, "ss", (char *s, char *f), intret(*s && *f && hasflag(s, *f) ? 1 : 0));

ICOMMAND(IDF_SAFE, veccolour, "i", (int *c), result(vec::fromcolor(*c)));

void veccolourhsv(int *c) { result(colourrgbtohsv(vec::fromcolor(*c))); }
COMMAND(IDF_SAFE, veccolourhsv, "i");

void veccolourrgbtohsv(float *r, float *g, float *b) { result(colourrgbtohsv(vec(*r, *g, *b))); }
COMMAND(IDF_SAFE, veccolourrgbtohsv, "fff");

void veccolourhsvtorgb(float *h, float *s, float *v) { result(colourhsvtorgb(vec(*h, *s, *v))); }
COMMAND(IDF_SAFE, veccolourhsvtorgb, "fff");

void intcolour(float *r, float *g, float *b) { intret(vec(*r, *g, *b).tohexcolor()); }
COMMAND(IDF_SAFE, intcolour, "fff");

void intcolourhsv(float *h, float *s, float *v) { intret(colourhsvtorgb(vec(*h, *s, *v)).tohexcolor()); }
COMMAND(IDF_SAFE, intcolourhsv, "fff");

void intcolourb(int *r, int *g, int *b) { intret(bvec(*r, *g, *b).tohexcolor()); }
COMMAND(IDF_SAFE, intcolourb, "iii");

int scalecolour(int c, int m) { return vec::fromcolor(c).mul(vec::fromcolor(m)).tohexcolor(); }
ICOMMAND(IDF_SAFE, scalecolour, "ii", (int *c, int *m), intret(scalecolour(*c, *m)));

int modcolour(int c, float m) { return vec::fromcolor(c).mul(m).tohexcolor(); }
ICOMMAND(IDF_SAFE, modcolour, "if", (int *c, float *m), intret(modcolour(*c, *m)));

int mulcolour(int c, int m) { return vec::fromcolor(c).mul(vec::fromcolor(m)).tohexcolor(); }
ICOMMAND(IDF_SAFE, mulcolour, "ii", (int *c, int *m), intret(mulcolour(*c, *m)));

int skewcolour(int c, int m, float s) { return vec::fromcolor(c).mul(1-s).add(vec::fromcolor(m).mul(s)).clamp(0.f, 1.f).tohexcolor(); }
ICOMMAND(IDF_SAFE, skewcolour, "iif", (int *c, int *m, float *s), intret(skewcolour(*c, *m, clamp(*s, 0.f, 1.f))));

FVAR(IDF_PERSIST, textcolourlevel, 0, 0.55f, 1); // minimum luma of a colour drawn as text

// lifts a colour to the minimum luma by scaling it up, then mixing in white for what scaling can't reach
int textcolour(int c, float level)
{
    vec v = vec::fromcolor(c);
    float luma = v.dot(vec(0.2126f, 0.7152f, 0.0722f));
    if(luma >= level) return c;
    float peak = max(v.x, max(v.y, v.z));
    if(peak > 0)
    {
        float scale = min(level / luma, 1 / peak);
        v.mul(scale);
        luma *= scale;
    }
    if(luma < level)
    {
        float mix = (level - luma) / (1 - luma);
        v.mul(1 - mix).add(mix);
    }
    return v.clamp(0.f, 1.f).tohexcolor();
}
int textcolour(int c) { return textcolour(c, textcolourlevel); }
ICOMMAND(IDF_SAFE, textcolour, "i", (int *c), intret(textcolour(*c)));

float magcolour(int c, bool renorm = false)
{
    float mag = vec::fromcolor(c).magnitude();
    if(renorm) mag *= 0.57735054f; // 1/sqrt(3) or 1.73205f
    return mag;
}
ICOMMAND(IDF_SAFE, magcolour, "ib", (int *c, int *r), floatret(magcolour(*c, *r >= 0 ? *r != 0 : false)));

float distcolour(int c, int m) { return vec::fromcolor(c).dist(vec::fromcolor(m)); }
ICOMMAND(IDF_SAFE, distcolour, "ii", (int *c, int *m), floatret(distcolour(*c, *m)));

int normcolour(int c) { return vec::fromcolor(c).normalize().tohexcolor(); }
ICOMMAND(IDF_SAFE, normcolour, "i", (int *c), intret(normcolour(*c)));

void modcolourhsv(int *c, float *h, float *s, float *v)
{
    vec newcol = colourrgbmodhsv(vec::fromcolor(*c), vec(*h, *s, *v));
    intret(newcol.tohexcolor());
}
COMMAND(IDF_SAFE, modcolourhsv, "ifff");

void modcolourhsvvec(float *r, float *g, float *b, float *h, float *s, float *v)
{
    vec newcol = colourrgbmodhsv(vec(*r, *g, *b), vec(*h, *s, *v));
    result(newcol);
}
COMMAND(IDF_SAFE, modcolourhsvvec, "ffffff");

void lerpcolourhsv(int *c, int *m, float *t, int *mask)
{
    vec newcol = colourrgblerphsv(vec::fromcolor(*c), vec::fromcolor(*m), *t, *mask ? *mask : HSV_MASK_ALL);
    intret(newcol.tohexcolor());
}
COMMAND(IDF_SAFE, lerpcolourhsv, "iifi");

void lerpcolourhsvvec(float *r, float *g, float *b, float *r2, float *g2, float *b2, float *t, int *mask)
{
    vec newcol = colourrgblerphsv(vec(*r, *g, *b), vec(*r2, *g2, *b2), *t, *mask ? *mask : HSV_MASK_ALL);
    result(newcol);
}
COMMAND(IDF_SAFE, lerpcolourhsvvec, "fffffffi");

char *limitstring(const char *str, size_t len)
{
    static bigstring limitstrtext;
    copystring(limitstrtext, str, len);
    return limitstrtext;
}
ICOMMAND(IDF_SAFE, limitstring, "si", (char *s, int *n), result(limitstring(s, *n)));

ICOMMAND(IDF_SAFE, lerp,    "iif", (int *a, int *b, float *t),     intret(lerp(*a, *b, *t)));
ICOMMAND(IDF_SAFE, lerpf,   "fff", (float *a, float *b, float *t), floatret(lerp(*a, *b, *t)));
ICOMMAND(IDF_SAFE, lerp360, "fff", (float *a, float *b, float *t), floatret(lerp360(*a, *b, *t)));

ICOMMAND(IDF_SAFE, animstep, "fii", (float *value, int *ms, int *dir),
{
    float change = (1.0f / (*ms / (float)curtime) * *dir);

    floatret(clamp(*value + change, 0.0f, 1.0f));
});

ICOMMAND(IDF_SAFE, smoothstep, "f", (float *t), floatret(smoothinterp(clamp(*t, 0.0f, 1.0f))));

struct mrandom
{
    int delay, limit, iter, last, value;
    mrandom() : delay(0), limit(0), iter(0), last(0), value(0) {}
    ~mrandom() {}
};
vector<mrandom> mrandoms;

int mrnd(int delay, int limit, int millis)
{
    if(delay <= 0 || limit <= 0 || millis <= 0) return 0;
    int iter = round(floorf(millis / delay));
    loopvrev(mrandoms)
    {
        mrandom &m = mrandoms[i];
        if(m.delay != delay || m.limit != limit)
        {
            if(totalmillis - m.last > m.delay * 10) mrandoms.remove(i);
            continue;
        }
        if(iter != m.iter)
        {
            m.value = rnd(m.limit);
            m.iter = iter;
        }
        m.last = totalmillis;
        return m.value;
    }
    mrandom &m = mrandoms.add();
    m.delay = delay;
    m.limit = limit;
    m.iter = iter;
    m.last = totalmillis;
    m.value = rnd(m.limit);
    return m.value;
}
ICOMMAND(IDF_SAFE, mrnd, "iii", (int *delay, int *limit, int *millis), intret(mrnd(*delay, *limit, *millis > 0 ? *millis : lastmillis)));

void clear_command()
{
    enumerate(idents, ident, i,
    {
        if(i.type==ID_ALIAS)
        {
            DELETEA(i.name);
            i.forcenull();
            DELETEA(i.code);
        }
    });
    mrandoms.setsize(0);
}

#define COLOURDARK 0.4f
#define COLOURVAR(a,b) \
    VAR(IDF_PERSIST|IDF_HEX, colour##a, 0, b, 0xFFFFFF); \
    VAR(IDF_PERSIST|IDF_HEX, colourdark##a, 0, ((int(COLOURDARK*((b>>16)&0xFF)))<<16)|((int(COLOURDARK*((b>>8)&0xFF)))<<8)|(int(COLOURDARK*(b&0xFF))), 0xFFFFFF);

VAR(IDF_PERSIST|IDF_HEX, colourblack, 0, 0x000000, 0xFFFFFF);
VAR(IDF_PERSIST|IDF_HEX, colourwhite, 0, 0xFFFFFF, 0xFFFFFF);

COLOURVAR(green, 0x00FF00);
COLOURVAR(blue, 0x0000FF);
COLOURVAR(yellow, 0xFFFF00);
COLOURVAR(red, 0xFF0000);
COLOURVAR(grey, 0xB0B0B0);
COLOURVAR(magenta, 0xFF80FF);
COLOURVAR(orange, 0xFF4000);
COLOURVAR(cyan, 0x00FFFF);
COLOURVAR(pink, 0xFF8080);
COLOURVAR(violet, 0xB060FF);
COLOURVAR(purple, 0xFF00FF);
COLOURVAR(brown, 0xA05030);
COLOURVAR(chartreuse, 0xB0FF00);

vec pulsecolour(int n, int cycle)
{
    int q = clamp(n, 0, int(PULSE_LAST));
    if(cycle < 0) return vec::fromcolor(pulsecols[q][rnd(PULSE_COLS)]);
    size_t seed = lastmillis/cycle;
    int n1 = detrnd(seed, 2*PULSE_COLS), n2 = detrnd(seed + 1, 2*PULSE_COLS);
    return vec::fromcolor(pulsecols[q][n1%PULSE_COLS]).lerp(vec::fromcolor(pulsecols[q][n2%PULSE_COLS]), (lastmillis%cycle)/float(cycle));
}

int pulsehexcol(int n, int cycle)
{
    if(cycle < 0) return pulsecols[clamp(n, 0, int(PULSE_LAST))][rnd(PULSE_COLS)];
    bvec h = bvec::fromcolor(pulsecolour(n, cycle));
    return (h.r<<16)|(h.g<<8)|h.b;
}

vec getpulsecolour(int n, int cycle)
{
    if(n >= 0) return vec::fromcolor(n);
    return pulsecolour(INVPULSE(n), cycle);
}

int getpulsehexcol(int n, int cycle)
{
    if(n >= 0) return n;
    return pulsehexcol(INVPULSE(n), cycle);
}
ICOMMAND(IDF_SAFE, pulsecolour, "ib", (int *n, int *cycle), intret(pulsehexcol(*n, *cycle >= -1 ? *cycle : int(PULSE_CYCLE))));
ICOMMAND(IDF_SAFE, getpulsecolour, "ib", (int *n, int *cycle), intret(getpulsehexcol(*n, *cycle >= -1 ? *cycle : int(PULSE_CYCLE))));

#ifndef STANDALONE
vec pulsecolour(physent *d, int n, int cycle)
{
    int q = clamp(n, 0, int(PULSE_LAST));
    if(cycle < 0) return vec::fromcolor(pulsecols[q][rnd(PULSE_COLS)]);
    if(!d) d = camera1;
    size_t seed = size_t(d) + (lastmillis/cycle);
    int n1 = detrnd(seed, 2*PULSE_COLS), n2 = detrnd(seed + 1, 2*PULSE_COLS);
    return vec::fromcolor(pulsecols[q][n1%PULSE_COLS]).lerp(vec::fromcolor(pulsecols[q][n2%PULSE_COLS]), (lastmillis%cycle)/float(cycle));
}

int pulsehexcol(physent *d, int n, int cycle)
{
    if(cycle < 0) return pulsecols[clamp(n, 0, int(PULSE_LAST))][rnd(PULSE_COLS)];
    if(!d) d = camera1;
    bvec h = bvec::fromcolor(pulsecolour(d, n, cycle));
    return (h.r<<16)|(h.g<<8)|h.b;
}

vec getpulsecolour(physent *d, int n, int cycle)
{
    if(n >= 0) return vec::fromcolor(n);
    return pulsecolour(d, INVPULSE(n), cycle);
}

int getpulsehexcol(physent *d, int n, int cycle)
{
    if(n >= 0) return n;
    return pulsehexcol(d, INVPULSE(n), cycle);
}
#endif

static const char *printables = "ABCDEFGHIJKLMNOPQRSTUVWXYZ123456789";
const char *getprintable(int arg)
{
    static string buf;
    if(arg < 0) arg = rnd(int(strlen(printables)));
    else arg %= int(strlen(printables));
    buf[0] = printables[arg];
    buf[1] = '\0';
    return buf;
}
ICOMMAND(IDF_SAFE, getprintable, "i", (int *n), result(getprintable(*n)));

ICOMMAND(IDF_SAFE, popcount, "i", (int *n), intret(POPCOUNT(*n)));

#ifdef CSPERF
void csperfnewstring()
{
    csperf.newstrsall++;
    if(rundepth) csperf.newstrs++;
}

static void csperfreset()
{
    csperf = csperfstate();
    csperf.startframe = frameloops;
}
COMMAND(0, csperfreset, "");

static void csperfreport(const char *tag)
{
    double f = max(frameloops - csperf.startframe, 1), ms = 1000.0/SDL_GetPerformanceFrequency();
    conoutf(colourwhite, "CSPERF %s frames=%d runms=%.3f compilems=%.3f ops=%.0f compiles=%.2f cachehit=%.2f cachemiss=%.2f aliascall=%.1f aliascompile=%.2f aliasdiscard=%.2f "
        "forcecode=%.2f comcall=%.1f callcmd=%.1f strlookup=%.1f parselist=%.1f conc=%.1f lockwalk=%.1f newstrs=%.1f newstrsall=%.1f compqueued=%.2f compdone=%.2f",
        tag, int(f), csperf.runticks*ms/f, csperf.compileticks*ms/f, csperf.ops/f, csperf.compiles/f, csperf.cachehit/f, csperf.cachemiss/f, csperf.aliascall/f, csperf.aliascompile/f,
        csperf.aliasdiscard/f, csperf.forcecode/f, csperf.comcall/f, csperf.callcmd/f, csperf.strlookup/f, csperf.parselist/f, csperf.conc/f, csperf.lockwalk/f, csperf.newstrs/f,
        csperf.newstrsall/f, csperf.compqueued/f, csperf.compdone/f);

    int used = 0, maxchain = 0;
    loopi(idents.size)
    {
        int chain = 0;
        for(hashnameset<ident>::chain *c = idents.chains[i]; c; c = c->next) chain++;
        if(chain) used++;
        maxchain = max(maxchain, chain);
    }
    conoutf(colourwhite, "CSIDENTS %s idents=%d buckets=%d used=%d maxchain=%d", tag, idents.numelems, idents.size, used, maxchain);
    conoutf(colourwhite, "CSLIST %s listelem=%.1f at=%.1f listlen=%.1f floatstr=%.1f", tag, csperf.listelem/f, csperf.at/f, csperf.listlen/f, csperf.floatstr/f);

    string ops = "";
    int numops = 0;
    loopi(256) if(csperf.ophist[i]/f >= 20)
    {
        concformatstring(ops, " %d:%d=%.0f", i&CODE_OP_MASK, i>>CODE_RET, csperf.ophist[i]/f);
        if(++numops%12) continue;
        conoutf(colourwhite, "CSOPS %s%s", tag, ops);
        ops[0] = '\0';
    }
    if(ops[0]) conoutf(colourwhite, "CSOPS %s%s", tag, ops);
}
COMMAND(0, csperfreport, "s");

// writes every identifier with its type, flags and value, sorted by name, so two builds can be compared
static void csperfdump(const char *name)
{
    stream *f = openutf8file(name, "w");
    if(!f) return;
    vector<ident *> ids;
    enumerate(idents, ident, id, ids.add(&id));
    ids.sortname();
    loopv(ids)
    {
        ident &id = *ids[i];
        f->printf("%d %d %s", id.type, id.flags, escapeid(id));
        switch(id.type)
        {
            case ID_VAR: f->printf(" %s\n", intstr(&id)); break;
            case ID_FVAR: f->printf(" %s\n", floatstr(*id.storage.f)); break;
            case ID_SVAR: f->printf(" %s\n", escapestring(*id.storage.s)); break;
            case ID_ALIAS: f->printf(" %d %s\n", id.valtype, escapestring(id.getstr())); break;
            case ID_COMMAND: f->printf(" %s\n", id.args); break;
            default: f->printf("\n"); break;
        }
    }
    delete f;
}
COMMAND(0, csperfdump, "s");
#endif
