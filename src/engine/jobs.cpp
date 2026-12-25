// jobs.cpp: worker threads, and handing what they finish back to the main thread

#include "cube.h"
#include "jobs.h"

#define JOBMAXBYTES (size_t(128)<<20)

struct joblock
{
    SDL_mutex *mutex;

    joblock(SDL_mutex *mutex) : mutex(mutex) { SDL_LockMutex(mutex); }
    ~joblock() { SDL_UnlockMutex(mutex); }
};

static double millissince(Uint64 start)
{
    return double(SDL_GetPerformanceCounter() - start)*1000/SDL_GetPerformanceFrequency();
}

jobpool::jobpool() : playworkers(0), loadworkers(0), alive(0), applying(0), loading(false), closing(false), held(0), maxbytes(JOBMAXBYTES), lastid(0)
{
    mutex = SDL_CreateMutex();
    wake = SDL_CreateCond();
    done = SDL_CreateCond();
}

// only once shutdown() has returned true
jobpool::~jobpool()
{
    SDL_DestroyCond(done);
    SDL_DestroyCond(wake);
    SDL_DestroyMutex(mutex);
}

int jobpool::allowed(bool low) const
{
    return low ? playworkers : (loading ? max(loadworkers - playworkers, 0) : 0);
}

int jobpool::find(uint id) const
{
    loopv(jobs) if(jobs[i].id == id) return i;
    return -1;
}

// one that is partly applied comes before any other
int jobpool::next(int state) const
{
    int best = -1;
    loopv(jobs)
    {
        const entry &e = jobs[i];
        if(e.state != state) continue;
        if(best >= 0)
        {
            const entry &b = jobs[best];
            if(e.started != b.started) { if(b.started) continue; }
            else if(e.priority != b.priority) { if(e.priority < b.priority) continue; }
            else if(e.id > b.id) continue;
        }
        best = i;
    }
    return best;
}

int jobpool::workerloop(void *data)
{
    worker &w = *(worker *)data;
    jobpool &p = *w.pool;
    if(w.low) SDL_SetThreadPriority(SDL_THREAD_PRIORITY_LOW);
    joblock lock(p.mutex);
    while(!p.closing)
    {
        int n = w.index < p.allowed(w.low) ? p.next(QUEUED) : -1;
        // the first in line waits for room rather than being passed by smaller ones for as long as they keep coming
        if(n < 0 || !p.fits(p.jobs[n])) SDL_CondWait(p.wake, p.mutex);
        else p.runjob(p.jobs[n].id);
    }
    p.alive--;
    SDL_CondBroadcast(p.done);
    return 0;
}

void jobpool::startworkers()
{
    loopi(2) while(workers[i].length() < allowed(i != 0))
    {
        worker *w = new worker;
        w->pool = this;
        w->index = workers[i].length();
        w->low = i != 0;
        alive++;
        w->thread = SDL_CreateThread(workerloop, "asset worker", w);
        if(!w->thread)
        {
            alive--;
            delete w;
            break;
        }
        workers[i].add(w);
    }
}

void jobpool::setworkers(int play, int load)
{
    joblock lock(mutex);
    playworkers = max(play, 0);
    loadworkers = max(load, playworkers);
    if(jobs.length()) startworkers();
    SDL_CondBroadcast(wake);
}

void jobpool::setloading(bool on)
{
    joblock lock(mutex);
    if(loading == on) return;
    loading = on;
    if(jobs.length()) startworkers();
    SDL_CondBroadcast(wake);
}

void jobpool::setmaxbytes(size_t size)
{
    joblock lock(mutex);
    maxbytes = size;
    SDL_CondBroadcast(wake);
}

uint jobpool::submit(assetjob *job, int kind, int priority)
{
    joblock lock(mutex);
    if(closing)
    {
        job->dropped();
        delete job;
        return 0;
    }
    if(!++lastid) ++lastid;
    entry &e = jobs.add();
    e.job = job;
    e.bytes = 0;
    e.id = lastid;
    e.priority = priority;
    e.kind = kind;
    e.state = QUEUED;
    e.started = false;
    startworkers();
    SDL_CondBroadcast(wake); // signalling could wake one that isn't allowed to run now
    return lastid;
}

bool jobpool::setpriority(uint id, int priority)
{
    joblock lock(mutex);
    int n = find(id);
    if(n < 0) return false;
    jobs[n].priority = priority;
    SDL_CondBroadcast(wake); // it may fit where the one it passed didn't
    return true;
}

bool jobpool::pending(uint id)
{
    joblock lock(mutex);
    int n = find(id);
    return n >= 0 && !jobs[n].job->cancelled();
}

// called with the lock held, which it lets go of in the meantime
void jobpool::runjob(uint id)
{
    entry &e = jobs[find(id)];
    assetjob *job = e.job;
    e.state = RUNNING;
    e.bytes = job->bytes;
    held += e.bytes;
    SDL_UnlockMutex(mutex);
    job->run();
    SDL_LockMutex(mutex);
    entry &f = jobs[find(id)]; // others have come and gone
    held += job->bytes;
    held -= f.bytes;
    f.bytes = job->bytes;
    f.state = FINISHED;
    SDL_CondBroadcast(done);
    SDL_CondBroadcast(wake); // it may have turned out smaller
}

// takes out what was cancelled, which is safe to delete once no worker has it
void jobpool::drop(vector<assetjob *> &gone)
{
    loopvrev(jobs)
    {
        entry &e = jobs[i];
        if(!e.job->cancelled() || e.state == RUNNING || e.state == APPLYING) continue;
        held -= e.bytes;
        gone.add(e.job);
        jobs.removeunordered(i);
    }
    if(gone.length()) SDL_CondBroadcast(wake);
}

bool jobpool::cancel(uint id)
{
    vector<assetjob *> gone;
    assetjob *job = NULL;
    {
        joblock lock(mutex);
        int n = find(id);
        if(n < 0 || jobs[n].job->cancelled()) return false;
        job = jobs[n].job;
        SDL_AtomicSet(&job->stopping, 1);
        drop(gone);
    }
    job->dropped();
    gone.deletecontents();
    return true;
}

void jobpool::cancelall(int kind)
{
    vector<assetjob *> told, gone;
    {
        joblock lock(mutex);
        loopv(jobs) if((kind < 0 || jobs[i].kind == kind) && !jobs[i].job->cancelled())
        {
            SDL_AtomicSet(&jobs[i].job->stopping, 1);
            told.add(jobs[i].job);
        }
        drop(gone);
    }
    loopv(told) told[i]->dropped();
    gone.deletecontents();
}

// one step, true if that was the last; called without the lock, as applying can submit and cancel others
bool jobpool::applyjob(uint id)
{
    assetjob *job = NULL;
    {
        joblock lock(mutex);
        entry &e = jobs[find(id)];
        e.state = APPLYING;
        e.started = true;
        job = e.job;
    }
    applying++;
    bool finished = job->apply();
    applying--;
    {
        joblock lock(mutex);
        int n = find(id);
        entry &e = jobs[n];
        if(!finished && !job->cancelled())
        {
            e.state = FINISHED;
            return false;
        }
        held -= e.bytes;
        jobs.removeunordered(n);
        SDL_CondBroadcast(wake);
    }
    delete job;
    return finished;
}

// whether any worker may take a job
bool jobpool::manned() const
{
    loopi(2) if(min(allowed(i != 0), workers[i].length()) > 0) return true;
    return false;
}

// how many are left that haven't been cancelled
int jobpool::left() const
{
    int count = 0;
    loopv(jobs) if(!jobs[i].job->cancelled()) count++;
    return count;
}

// applies one step of a finished job, after waiting for one a moment if asked to; false if there was none
bool jobpool::step(bool wait)
{
    vector<assetjob *> gone;
    uint id = 0;
    {
        joblock lock(mutex);
        drop(gone);
        int n = next(FINISHED);
        if(n >= 0) id = jobs[n].id;
        else if(!manned())
        {
            if((n = next(QUEUED)) >= 0)
            {
                id = jobs[n].id;
                runjob(id);
            }
        }
        if(!id && wait && left()) SDL_CondWaitTimeout(done, mutex, 1);
    }
    gone.deletecontents();
    if(id) applyjob(id);
    return id != 0;
}

void jobpool::update(int millis)
{
    if(applying) return;
    Uint64 start = SDL_GetPerformanceCounter();
    while(step(false) && millissince(start) < millis);
}

bool jobpool::work(int millis)
{
    if(applying) return false; // the job being applied is one of those left
    Uint64 start = SDL_GetPerformanceCounter();
    for(;;)
    {
        step(true);
        {
            joblock lock(mutex);
            if(!left()) return false;
        }
        if(millissince(start) >= millis) return true;
    }
}

bool jobpool::finish(uint id)
{
    for(;;)
    {
        {
            joblock lock(mutex);
            int n = find(id);
            if(n < 0 || jobs[n].job->cancelled() || jobs[n].state == APPLYING) return false;
            if(jobs[n].state == QUEUED) runjob(id);
            else if(jobs[n].state == RUNNING)
            {
                SDL_CondWait(done, mutex);
                continue;
            }
        }
        if(applyjob(id)) return true;
    }
}

void jobpool::finishall()
{
    while(work(1000));
}

bool jobpool::shutdown(int millis)
{
    cancelall();
    {
        joblock lock(mutex);
        closing = true;
        SDL_CondBroadcast(wake);
        Uint64 start = SDL_GetPerformanceCounter();
        while(alive)
        {
            int remain = millis - int(millissince(start));
            if(remain <= 0) return false;
            SDL_CondWaitTimeout(done, mutex, remain);
        }
    }
    loopi(2)
    {
        loopvj(workers[i]) SDL_WaitThread(workers[i][j]->thread, NULL);
        workers[i].deletecontents();
    }
    vector<assetjob *> gone;
    {
        joblock lock(mutex);
        drop(gone);
    }
    gone.deletecontents();
    return true;
}

void jobpool::getstats(jobstats &s)
{
    joblock lock(mutex);
    s.queued = s.running = s.finished = 0;
    loopv(jobs) switch(jobs[i].state)
    {
        case QUEUED: s.queued++; break;
        case RUNNING: s.running++; break;
        default: s.finished++; break;
    }
    s.workers = min(allowed(false), workers[0].length()) + min(allowed(true), workers[1].length());
    s.bytes = held;
}

// never deleted, as a worker that couldn't be stopped goes on using it while the game exits
jobpool &assetjobs = *new jobpool;
