// work done on other threads, such as decoding images, and handed back to the main thread
//
// A job is made and submitted on the main thread, run() happens on a worker, then apply() and the delete are back on the main
// thread. A worker has only what the job was given: run() never uses GL, the interpreter, the console, findfile() or anything
// else shared, and leaves what went wrong in the job's error for apply() to print. Everything else here is for the main thread.

#define JOBMAXSTARTED 128 // running or waiting to be applied, however small, as these are looked through often

// what a job is for, so those of one kind can be cancelled together
enum { JOB_TEXTURE = 0, JOB_MODEL, JOB_SOUND, JOB_WORLD, JOB_KINDS };

struct assetjob
{
    size_t bytes; // what the result takes in memory, an estimate until run() corrects it
    string error;

    assetjob(size_t bytes = 0) : bytes(bytes) { error[0] = '\0'; SDL_AtomicSet(&stopping, 0); }
    virtual ~assetjob() {}

    virtual void run() = 0;
    virtual bool apply() = 0; // one step of using the result, called again until it returns true; keep each step short
    virtual void dropped() {} // cancelled, so apply() won't be called again; a worker may still be in run()

    bool cancelled() { return SDL_AtomicGet(&stopping) != 0; } // for a long run() to give up early

private:
    friend struct jobpool;
    SDL_atomic_t stopping;
};

struct jobstats
{
    int queued, running, finished, workers;
    size_t bytes; // held by running and finished jobs
};

struct jobpool
{
    jobpool();
    ~jobpool();

    // how many workers may run at once during play and while loading, threads being started when there is something to do; with
    // none at all, the main thread runs the jobs itself
    void setworkers(int play, int load);
    void setloading(bool on);
    void setmaxbytes(size_t size);

    // the pool owns the job from here on; the id is never used again, so one kept for a job that has gone finds nothing
    uint submit(assetjob *job, int kind, int priority = 0); // higher priorities first, then the oldest
    bool setpriority(uint id, int priority);
    bool pending(uint id);

    bool cancel(uint id);
    void cancelall(int kind = -1);

    void update(int millis); // applies finished jobs for about this long, at least one step
    bool work(int millis); // likewise, but waits for jobs to finish in the meantime; false once none are left, or from apply()
    bool finish(uint id); // applies this job before returning, running it here if no worker has started it; false if it's gone
    void finishall();

    bool shutdown(int millis); // false if a worker was still busy after this long, which leaves everything it uses in place
    bool stopped() { return SDL_AtomicGet(&alive) == 0; } // without the lock, so it can be asked after a crash

    void getstats(jobstats &s);

private:
    enum { QUEUED = 0, RUNNING, FINISHED, APPLYING };

    struct entry
    {
        assetjob *job;
        size_t bytes; // counted in held
        uint id;
        int priority;
        uchar kind, state;
        bool started; // some of it has been applied
    };

    // a thread that lowered its priority often isn't allowed to raise it again, so those for loading are separate
    struct worker
    {
        jobpool *pool;
        SDL_Thread *thread;
        int index;
        bool low;
    };

    SDL_mutex *mutex;
    SDL_cond *wake[2], *done; // for each kind of worker, and for the main thread
    // a low priority worker can be paused at any point, so what it does with the lock held can't take longer the more jobs wait
    vector<entry> queue; // a heap, the next to run first
    vector<entry> jobs; // those a worker has started
    vector<worker *> workers[2]; // normal and low priority
    int playworkers, loadworkers, applying;
    SDL_atomic_t alive;
    int idle[2], dead; // workers asleep, and cancelled ones still in jobs
    bool loading, closing;
    size_t held, maxbytes;
    uint lastid;

    int allowed(bool low) const;
    static bool before(const entry &a, const entry &b) { return a.priority != b.priority ? a.priority > b.priority : a.id < b.id; }
    static int find(const vector<entry> &list, uint id);
    void sift(int n);
    entry unqueue(int n);
    int nextfinished() const;
    bool fits(const entry &e) const { return jobs.length() < JOBMAXSTARTED && (!held || held + e.job->bytes <= maxbytes); }
    void startworkers();
    void wakeworkers(bool all = true);
    void markdead(entry &e);
    void remove(int n);
    void runjob(int n);
    bool applyjob(uint id);
    bool manned() const;
    int left() const { return queue.length() + jobs.length() - dead; } // that haven't been cancelled
    bool step(bool wait);
    void drop(vector<assetjob *> &gone);
    static int workerloop(void *data);
};

extern jobpool &assetjobs;
