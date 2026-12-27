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

jobpool::jobpool() : playworkers(0), loadworkers(0), applying(0), dead(0), loading(false), closing(false), held(0), maxbytes(JOBMAXBYTES), lastid(0)
{
    SDL_AtomicSet(&alive, 0);
    mutex = SDL_CreateMutex();
    loopi(2)
    {
        wake[i] = SDL_CreateCond();
        idle[i] = 0;
    }
    done = SDL_CreateCond();
}

// only once shutdown() has returned true
jobpool::~jobpool()
{
    SDL_DestroyCond(done);
    loopi(2) SDL_DestroyCond(wake[i]);
    SDL_DestroyMutex(mutex);
}

int jobpool::allowed(bool low) const
{
    return low ? playworkers : (loading ? max(loadworkers - playworkers, 0) : 0);
}

int jobpool::find(const vector<entry> &list, uint id)
{
    loopv(list) if(list[i].id == id) return i;
    return -1;
}

// puts a queued job where it belongs in the heap; vector's own functions compare floats, which can't tell large ids apart
void jobpool::sift(int n)
{
    while(n > 0)
    {
        int parent = (n - 1)/2;
        if(!before(queue[n], queue[parent])) break;
        swap(queue[n], queue[parent]);
        n = parent;
    }
    for(;;)
    {
        int first = n;
        loopi(2)
        {
            int child = 2*n + 1 + i;
            if(child < queue.length() && before(queue[child], queue[first])) first = child;
        }
        if(first == n) break;
        swap(queue[n], queue[first]);
        n = first;
    }
}

jobpool::entry jobpool::unqueue(int n)
{
    entry e = queue[n];
    queue.removeunordered(n);
    if(n < queue.length()) sift(n);
    return e;
}

// one that is partly applied comes before any other
int jobpool::nextfinished() const
{
    int best = -1;
    loopv(jobs)
    {
        const entry &e = jobs[i];
        if(e.state != FINISHED) continue;
        if(best < 0 || (e.started != jobs[best].started ? e.started : before(e, jobs[best]))) best = i;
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
        // the first in line waits for room rather than being passed by smaller ones for as long as they keep coming
        if(w.index >= p.allowed(w.low) || p.queue.empty() || !p.fits(p.queue[0]))
        {
            p.idle[w.low]++;
            SDL_CondWait(p.wake[w.low], p.mutex);
            p.idle[w.low]--;
        }
        else p.runjob(0);
    }
    SDL_CondBroadcast(p.done);
    SDL_AtomicAdd(&p.alive, -1);
    return 0;
}

// all of them when room was made, as several jobs may fit in it, or one of each kind for one new job
void jobpool::wakeworkers(bool all)
{
    loopi(2) if(idle[i] && allowed(i != 0) > 0)
    {
        // the one a signal reaches could be past the limit, once that has been lowered
        if(all || allowed(i != 0) < workers[i].length()) SDL_CondBroadcast(wake[i]);
        else SDL_CondSignal(wake[i]);
    }
}

void jobpool::markdead(entry &e)
{
    SDL_AtomicSet(&e.job->stopping, 1);
    dead++;
}

void jobpool::remove(int n)
{
    if(jobs[n].job->cancelled()) dead--;
    held -= jobs[n].bytes;
    jobs.removeunordered(n);
}

void jobpool::startworkers()
{
    loopi(2) while(workers[i].length() < allowed(i != 0))
    {
        worker *w = new worker;
        w->pool = this;
        w->index = workers[i].length();
        w->low = i != 0;
        SDL_AtomicAdd(&alive, 1);
        w->thread = SDL_CreateThread(workerloop, "asset worker", w);
        if(!w->thread)
        {
            SDL_AtomicAdd(&alive, -1);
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
    if(queue.length()) startworkers();
    wakeworkers();
}

void jobpool::setloading(bool on)
{
    joblock lock(mutex);
    if(loading == on) return;
    loading = on;
    if(queue.length()) startworkers();
    wakeworkers();
}

void jobpool::setmaxbytes(size_t size)
{
    joblock lock(mutex);
    maxbytes = size;
    wakeworkers();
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
    entry &e = queue.add();
    e.job = job;
    e.bytes = 0;
    e.id = lastid;
    e.priority = priority;
    e.kind = kind;
    e.state = QUEUED;
    e.started = false;
    sift(queue.length()-1);
    startworkers();
    wakeworkers(false);
    return lastid;
}

bool jobpool::setpriority(uint id, int priority)
{
    joblock lock(mutex);
    int n = find(queue, id);
    if(n >= 0)
    {
        if(queue[n].priority == priority) return true;
        queue[n].priority = priority;
        sift(n);
        wakeworkers(); // it, or one it was ahead of, may fit where the first in line didn't
        return true;
    }
    n = find(jobs, id);
    if(n < 0) return false;
    jobs[n].priority = priority;
    return true;
}

bool jobpool::pending(uint id)
{
    joblock lock(mutex);
    if(find(queue, id) >= 0) return true;
    int n = find(jobs, id);
    return n >= 0 && !jobs[n].job->cancelled();
}

// runs a queued job; called with the lock held, which it lets go of in the meantime
void jobpool::runjob(int n)
{
    entry e = unqueue(n);
    e.state = RUNNING;
    e.bytes = e.job->bytes;
    held += e.bytes;
    jobs.add(e);
    SDL_UnlockMutex(mutex);
    e.job->run();
    SDL_LockMutex(mutex);
    entry &f = jobs[find(jobs, e.id)]; // others have come and gone
    size_t bytes = e.job->bytes;
    if(bytes < f.bytes) wakeworkers();
    held += bytes;
    held -= f.bytes;
    f.bytes = bytes;
    f.state = FINISHED;
    SDL_CondBroadcast(done);
}

// takes out what was cancelled, which is safe to delete once no worker has it
void jobpool::drop(vector<assetjob *> &gone)
{
    if(!dead) return;
    loopvrev(jobs)
    {
        entry &e = jobs[i];
        if(!e.job->cancelled() || e.state != FINISHED) continue;
        gone.add(e.job);
        remove(i);
    }
    if(gone.length()) wakeworkers();
}

bool jobpool::cancel(uint id)
{
    vector<assetjob *> gone;
    assetjob *job = NULL;
    {
        joblock lock(mutex);
        int n = find(queue, id);
        if(n >= 0)
        {
            job = unqueue(n).job;
            SDL_AtomicSet(&job->stopping, 1);
            gone.add(job);
            wakeworkers(); // the next in line may fit where this one didn't
        }
        else
        {
            n = find(jobs, id);
            if(n < 0 || jobs[n].job->cancelled()) return false;
            job = jobs[n].job;
            markdead(jobs[n]);
            drop(gone);
        }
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
        vector<entry> kept;
        loopv(queue)
        {
            if(kind >= 0 && queue[i].kind != kind) { kept.add(queue[i]); continue; }
            SDL_AtomicSet(&queue[i].job->stopping, 1);
            told.add(queue[i].job);
            gone.add(queue[i].job);
        }
        queue.setsize(0);
        loopv(kept)
        {
            queue.add(kept[i]);
            sift(i);
        }
        if(gone.length()) wakeworkers();
        loopv(jobs) if((kind < 0 || jobs[i].kind == kind) && !jobs[i].job->cancelled())
        {
            markdead(jobs[i]);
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
        int n = find(jobs, id);
        if(n < 0) return false; // deleting one that was cancelled can cancel others
        entry &e = jobs[n];
        e.state = APPLYING;
        e.started = true;
        job = e.job;
    }
    applying++;
    bool finished = job->apply();
    applying--;
    {
        joblock lock(mutex);
        int n = find(jobs, id);
        entry &e = jobs[n];
        if(!finished && !job->cancelled())
        {
            e.state = FINISHED;
            return false;
        }
        bool room = e.bytes > 0 || jobs.length() >= JOBMAXSTARTED;
        remove(n);
        if(room) wakeworkers();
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

// applies one step of a finished job, after waiting for one a moment if asked to; false if there was none
bool jobpool::step(bool wait)
{
    vector<assetjob *> gone;
    uint id = 0;
    {
        joblock lock(mutex);
        drop(gone);
        int n = nextfinished();
        if(n >= 0) id = jobs[n].id;
        else if(queue.length() && !manned())
        {
            id = queue[0].id;
            runjob(0);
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
            int n = find(queue, id);
            if(n >= 0) runjob(n);
            else
            {
                n = find(jobs, id);
                if(n < 0 || jobs[n].job->cancelled() || jobs[n].state == APPLYING) return false;
                if(jobs[n].state == RUNNING)
                {
                    SDL_CondWait(done, mutex);
                    continue;
                }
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
        loopi(2) SDL_CondBroadcast(wake[i]);
        Uint64 start = SDL_GetPerformanceCounter();
        while(!stopped())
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
    s.queued = queue.length();
    s.running = s.finished = 0;
    loopv(jobs) switch(jobs[i].state)
    {
        case RUNNING: s.running++; break;
        default: s.finished++; break;
    }
    s.workers = min(allowed(false), workers[0].length()) + min(allowed(true), workers[1].length());
    s.bytes = held;
}

// never deleted, as a worker that couldn't be stopped goes on using it while the game exits
jobpool &assetjobs = *new jobpool;
