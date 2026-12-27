// jobs.cpp: checks the worker threads in engine/jobs.cpp: order, cancelling, the memory limit, the time limit, finishing one
// job early and shutting down. Runs at startup in _DEBUG builds; to run it alone, with the thread sanitizer, build from src with:
//   g++ -g -O1 -std=c++17 -fsanitize=thread -DJOBS_MAIN -I. -Ishared -Iengine -Igame -Ienet/include -Isupport $(sdl2-config --cflags)
//       tests/jobs.cpp engine/jobs.cpp -o jobs $(sdl2-config --libs)
//   ./jobs
#include "cube.h"
#include "jobs.h"

#define JOBCHECK(c) do { if(!(c)) { printf("%s:%d: failed: %s\n", __FILE__, __LINE__, #c); fflush(stdout); abort(); } } while(0)

namespace
{
    SDL_atomic_t running, mostrunning, live;

    // counts what happens to it and can be held up in run() until released
    struct testjob : assetjob
    {
        int tag, delay, steps, applytime;
        vector<int> *order, *dropped_;
        SDL_sem *entered, *release;
        int data; // written by run() and read by apply(), for the thread sanitizer
        size_t result;

        testjob(int tag, vector<int> *order = NULL, size_t bytes = 0) :
            assetjob(bytes), tag(tag), delay(0), steps(1), applytime(0), order(order), dropped_(NULL), entered(NULL), release(NULL), data(0), result(bytes)
        {
            SDL_AtomicAdd(&live, 1);
        }
        ~testjob() { SDL_AtomicAdd(&live, -1); }

        void run()
        {
            int n = SDL_AtomicAdd(&running, 1) + 1, most;
            while(n > (most = SDL_AtomicGet(&mostrunning)) && !SDL_AtomicCAS(&mostrunning, most, n));
            if(entered) SDL_SemPost(entered);
            if(release) SDL_SemWait(release);
            if(delay) SDL_Delay(delay);
            data = tag + 1;
            bytes = result;
            if(tag == 13) formatstring(error, "job %d went wrong", tag);
            SDL_AtomicAdd(&running, -1);
        }

        bool apply()
        {
            JOBCHECK(data == tag + 1);
            if(tag == 13) JOBCHECK(!strcmp(error, "job 13 went wrong"));
            if(applytime) SDL_Delay(applytime);
            if(order) order->add(tag);
            return --steps <= 0;
        }

        void dropped() { if(dropped_) dropped_->add(tag); }
    };

    void waitfinished(jobpool &p, int count)
    {
        for(;;)
        {
            jobstats s;
            p.getstats(s);
            if(s.finished >= count) return;
            SDL_Delay(1);
        }
    }

    // a job that holds the only worker until told to go on
    struct blocker
    {
        SDL_sem *entered, *release;
        uint id;

        blocker(jobpool &p, int priority = 1000) : entered(SDL_CreateSemaphore(0)), release(SDL_CreateSemaphore(0))
        {
            testjob *j = new testjob(1000);
            j->entered = entered;
            j->release = release;
            id = p.submit(j, JOB_WORLD, priority);
            SDL_SemWait(entered);
        }
        ~blocker() { SDL_DestroySemaphore(entered); SDL_DestroySemaphore(release); }

        void go() { SDL_SemPost(release); }
    };

    void testorder()
    {
        jobpool p;
        p.setworkers(1, 1);
        vector<int> order;
        blocker b(p);
        uint last = 0;
        loopi(6) last = p.submit(new testjob(i, &order), JOB_TEXTURE, i%2);
        p.setpriority(last - 1, 5); // tag 4
        b.go();
        waitfinished(p, 7);
        p.finishall();
        static const int expected[] = { 4, 1, 3, 5, 0, 2 };
        JOBCHECK(order.length() == 6);
        loopi(6) JOBCHECK(order[i] == expected[i]);
        // and with many, moved about and some cancelled, still by priority and then age
        blocker c(p);
        vector<uint> ids;
        order.setsize(0);
        loopi(100) ids.add(p.submit(new testjob(i, &order), JOB_TEXTURE, (i*37)%7));
        for(int i = 0; i < 100; i += 3) p.setpriority(ids[i], i%5);
        for(int i = 1; i < 100; i += 10) p.cancel(ids[i]);
        c.go();
        waitfinished(p, 91);
        p.finishall();
        JOBCHECK(order.length() == 90);
        #define TESTPRIORITY(n) ((n)%3 ? ((n)*37)%7 : (n)%5)
        loopi(89)
        {
            int a = order[i], b = order[i+1];
            JOBCHECK(TESTPRIORITY(a) > TESTPRIORITY(b) || (TESTPRIORITY(a) == TESTPRIORITY(b) && a < b));
        }
        JOBCHECK(!p.pending(last) && !p.setpriority(last, 1) && !p.cancel(last) && !p.finish(last));
        JOBCHECK(p.shutdown(5000));
    }

    void testcancel()
    {
        jobpool p;
        p.setworkers(1, 1);
        vector<int> order, dropped;
        blocker b(p);
        uint ids[6];
        loopi(6)
        {
            testjob *j = new testjob(i, &order);
            j->dropped_ = &dropped;
            ids[i] = p.submit(j, i < 3 ? JOB_TEXTURE : JOB_MODEL);
        }
        JOBCHECK(p.cancel(ids[4]) && !p.cancel(ids[4]) && !p.pending(ids[4]));
        JOBCHECK(SDL_AtomicGet(&live) == 6);
        p.cancelall(JOB_TEXTURE);
        JOBCHECK(SDL_AtomicGet(&live) == 3 && dropped.length() == 4);
        // one that is running is told now, and its late result thrown away
        JOBCHECK(p.cancel(b.id) && !p.finish(b.id));
        JOBCHECK(SDL_AtomicGet(&live) == 3);
        b.go();
        p.finishall();
        JOBCHECK(order.length() == 2 && order[0] == 3 && order[1] == 5);
        waitfinished(p, 0);
        // and so is one that has finished
        uint id = p.submit(new testjob(7, &order), JOB_MODEL);
        waitfinished(p, 1);
        JOBCHECK(p.cancel(id));
        p.update(100);
        JOBCHECK(order.length() == 2);
        // or is partly applied
        testjob *j = new testjob(8, &order);
        j->steps = 3;
        id = p.submit(j, JOB_MODEL);
        waitfinished(p, 1);
        p.update(0);
        JOBCHECK(order.length() == 3 && p.pending(id));
        p.cancelall();
        p.update(100);
        JOBCHECK(order.length() == 3 && !p.pending(id));
        JOBCHECK(p.shutdown(5000) && !SDL_AtomicGet(&live));
    }

    void testbytes()
    {
        jobpool p;
        p.setworkers(4, 4);
        p.setmaxbytes(100);
        jobstats s;
        loopi(6) p.submit(new testjob(i, NULL, 40), JOB_TEXTURE);
        waitfinished(p, 2);
        SDL_Delay(20);
        p.getstats(s);
        JOBCHECK(s.finished == 2 && s.queued == 4 && s.bytes == 80); // a third doesn't fit until one is applied
        p.finishall();
        p.getstats(s);
        JOBCHECK(!s.bytes && !s.finished);

        // one that is too big for the limit runs alone
        SDL_AtomicSet(&mostrunning, 0);
        loopi(4) p.submit(new testjob(i, NULL, 500), JOB_TEXTURE);
        p.finishall();
        JOBCHECK(SDL_AtomicGet(&mostrunning) == 1);

        // nor do any number of small ones pile up
        loopi(JOBMAXSTARTED*3) p.submit(new testjob(i), JOB_TEXTURE);
        waitfinished(p, JOBMAXSTARTED);
        SDL_Delay(20);
        p.getstats(s);
        JOBCHECK(s.finished == JOBMAXSTARTED && s.queued == JOBMAXSTARTED*2);
        p.finishall();
        p.getstats(s);
        JOBCHECK(!s.finished && !s.queued);

        // the estimate gives way to what it came to
        testjob *j = new testjob(0, NULL, 90);
        j->result = 10;
        p.submit(j, JOB_TEXTURE);
        p.submit(new testjob(1, NULL, 90), JOB_TEXTURE);
        waitfinished(p, 2);
        p.getstats(s);
        JOBCHECK(s.bytes == 100);
        p.finishall();
        JOBCHECK(p.shutdown(5000));
    }

    void testtime()
    {
        jobpool p;
        p.setworkers(2, 2);
        vector<int> order;
        loopi(5)
        {
            testjob *j = new testjob(i, &order);
            j->applytime = 5;
            j->steps = i ? 1 : 2;
            p.submit(j, JOB_TEXTURE);
        }
        waitfinished(p, 5);
        p.update(0); // always one step
        JOBCHECK(order.length() == 1);
        uint urgent = p.submit(new testjob(9, &order), JOB_TEXTURE, 10);
        waitfinished(p, 6);
        p.update(3); // stops after the step that went over
        JOBCHECK(order.length() == 2 && order[0] == 0 && order[1] == 0); // what was started is seen through first
        p.update(0);
        JOBCHECK(order.length() == 3 && order[2] == 9 && !p.pending(urgent));
        while(p.work(1)) JOBCHECK(order.length() < 7);
        JOBCHECK(order.length() == 7);
        JOBCHECK(p.shutdown(5000));
    }

    void testfinish()
    {
        jobpool p;
        p.setworkers(1, 1);
        vector<int> order;
        blocker b(p);
        p.submit(new testjob(1, &order), JOB_TEXTURE);
        testjob *j = new testjob(2, &order);
        j->steps = 2;
        JOBCHECK(p.finish(p.submit(j, JOB_TEXTURE))); // with the worker busy it runs here
        JOBCHECK(order.length() == 2 && order[0] == 2 && order[1] == 2);
        b.go();
        JOBCHECK(p.finish(b.id));
        p.finishall();
        JOBCHECK(order.length() == 3);
        JOBCHECK(p.shutdown(5000));
    }

    struct nestedjob : testjob
    {
        jobpool &p;
        nestedjob(jobpool &p, vector<int> *order) : testjob(20, order), p(p) {}

        bool apply()
        {
            // the loading screen can be drawn from here, which must not start on another
            p.submit(new testjob(21, order), JOB_TEXTURE);
            p.update(100);
            JOBCHECK(!p.work(100) && order->empty());
            JOBCHECK(p.finish(p.submit(new testjob(22, order), JOB_TEXTURE)) && order->length() == 1);
            return testjob::apply();
        }
    };

    void testworkers()
    {
        jobpool p;
        vector<int> order;
        jobstats s;
        // with no workers the main thread does it all
        loopi(3) p.submit(new testjob(i, &order), JOB_TEXTURE);
        p.getstats(s);
        JOBCHECK(s.queued == 3 && !s.workers);
        p.finishall();
        JOBCHECK(order.length() == 3);

        p.setworkers(1, 4);
        JOBCHECK((p.getstats(s), s.workers) == 0); // none are started for nothing
        SDL_AtomicSet(&mostrunning, 0);
        loopi(8) { testjob *j = new testjob(i); j->delay = 5; p.submit(j, JOB_TEXTURE); }
        p.finishall();
        JOBCHECK(SDL_AtomicGet(&mostrunning) == 1);
        p.setloading(true);
        loopi(24) { testjob *j = new testjob(i); j->delay = 5; p.submit(j, JOB_TEXTURE); }
        p.finishall();
        JOBCHECK(SDL_AtomicGet(&mostrunning) > 1 && SDL_AtomicGet(&mostrunning) <= 4);
        // with a limit lowered below what was started, a new job still reaches one that may take it
        p.setloading(false);
        p.setworkers(4, 4);
        loopi(8) p.submit(new testjob(i), JOB_TEXTURE);
        p.finishall();
        p.setworkers(1, 1);
        loopi(50)
        {
            p.submit(new testjob(i), JOB_TEXTURE);
            waitfinished(p, 1);
            p.update(1000);
        }
        p.setworkers(0, 0);
        p.submit(new testjob(0), JOB_TEXTURE);
        p.finishall();
        p.setworkers(2, 2);

        order.setsize(0);
        p.submit(new nestedjob(p, &order), JOB_TEXTURE);
        p.finishall();
        JOBCHECK(order.length() == 3 && order[0] == 22 && order[1] == 20 && order[2] == 21);
        JOBCHECK(p.shutdown(5000));
    }

    void testshutdown()
    {
        jobpool *p = new jobpool;
        p->setworkers(1, 1);
        vector<int> dropped;
        blocker b(*p);
        testjob *j = new testjob(1);
        j->dropped_ = &dropped;
        p->submit(j, JOB_TEXTURE);
        Uint32 start = SDL_GetTicks();
        JOBCHECK(!p->shutdown(50)); // gives up on one that is stuck
        JOBCHECK(SDL_GetTicks() - start < 2000 && dropped.length() == 1);
        JOBCHECK(!p->stopped()); // so the game leaves without exit()
        JOBCHECK(!p->submit(new testjob(2), JOB_TEXTURE));
        b.go();
        JOBCHECK(p->shutdown(5000) && p->stopped());
        JOBCHECK(!SDL_AtomicGet(&live));
        delete p;
    }

    // everything at once, as maps changing in quick succession would
    void testchurn(int rounds)
    {
        jobpool p;
        int applied = 0;
        loopi(rounds)
        {
            p.setworkers(1 + i%3, 1 + i%5);
            p.setloading(i%2 != 0);
            p.setmaxbytes(50 + (i%4)*50);
            vector<int> order;
            uint first = 0;
            loopj(20)
            {
                testjob *t = new testjob(j, &order, (i*7 + j*13)%60);
                t->steps = 1 + j%3;
                uint id = p.submit(t, j%JOB_KINDS, j%4);
                if(!j) first = id;
            }
            if(i%3 == 0) p.finish(first + i%20);
            if(i%4 == 0) p.cancel(first + 3);
            if(i%5 == 0) p.cancelall(JOB_MODEL);
            loopj(4) p.update(0);
            if(i%2) p.cancelall();
            else p.finishall();
            applied += order.length();
        }
        JOBCHECK(applied > 0);
        JOBCHECK(p.shutdown(5000) && !SDL_AtomicGet(&live));
    }
}

void testjobs(int rounds)
{
    testorder();
    testcancel();
    testbytes();
    testtime();
    testfinish();
    testworkers();
    testshutdown();
    testchurn(rounds);
}

#ifdef JOBS_MAIN
int main(int argc, char **argv)
{
    testjobs(argc > 1 ? atoi(argv[1]) : 2000);
    printf("jobs: ok\n");
    return 0;
}
#endif
