#pragma once

#include <vector>
#include <pthread.h>
#include <algorithm>
#include <type_traits>

using std::vector;

class Matrix {
private:
    int rows;
    int columns;
    std::vector<double> data;
public:
    void resize(int newRows, int newColumns, double init_val = 0);
    double* operator[](int r);
    const double* operator[](int r) const;
    double* data_ptr();
    const double* data_ptr() const;

    Matrix(int r, int c, double init_val = 0) : rows(r), columns(c), data(r * c, init_val) {}
};

class PthreadPool {
    std::vector<pthread_t> workers;
    pthread_mutex_t mtx = PTHREAD_MUTEX_INITIALIZER;
    pthread_cond_t cvWork = PTHREAD_COND_INITIALIZER;
    pthread_cond_t cvDone = PTHREAD_COND_INITIALIZER;

    void (*fn)(void*, int, int) = nullptr;
    void* ctx = nullptr;
    int nextIdx = 0, endIdx = 0, step = 0, active = 0, gen = 0;
    bool stop = false;

    static void* workerLoop(void* arg) {
        auto* p = static_cast<PthreadPool*>(arg);
        int myGen = 0;
        pthread_mutex_lock(&p->mtx);
        while (true) {
            while (!p->stop && p->gen == myGen)
                pthread_cond_wait(&p->cvWork, &p->mtx);
            if (p->stop) break;
            myGen = p->gen;

            while (p->nextIdx < p->endIdx) {
                int s = p->nextIdx;
                int e = p->nextIdx = std::min(s + p->step, p->endIdx);
                pthread_mutex_unlock(&p->mtx);
                p->fn(p->ctx, s, e);
                pthread_mutex_lock(&p->mtx);
            }
            if (--p->active == 0) pthread_cond_signal(&p->cvDone);
        }
        pthread_mutex_unlock(&p->mtx);
        return nullptr;
    }

public:
    explicit PthreadPool(int n) : workers(std::max(0, n)) {
        for (auto& w : workers) pthread_create(&w, nullptr, workerLoop, this);
    }

    ~PthreadPool() {
        pthread_mutex_lock(&mtx);
        stop = true;
        pthread_cond_broadcast(&cvWork);
        pthread_mutex_unlock(&mtx);
        for (auto& w : workers) pthread_join(w, nullptr);
    }

    template <typename Func>
    void parallelFor(int start, int end, Func&& func, int minChunk = 4) {
        int total = end - start, n = workers.size();
        if (total <= minChunk || n <= 0) { func(start, end); return; }

        pthread_mutex_lock(&mtx);
        fn = [](void* c, int s, int e) { (*static_cast<std::remove_reference_t<Func>*>(c))(s, e); };
        ctx = &func;
        nextIdx = start;
        endIdx = end;
        step = std::max(minChunk, ((total + n) / (n + 1) + 7) & ~7);
        active = n;
        ++gen;
        pthread_cond_broadcast(&cvWork);

        while (nextIdx < endIdx) {
            int s = nextIdx;
            int e = nextIdx = std::min(s + step, endIdx);
            pthread_mutex_unlock(&mtx);
            func(s, e);
            pthread_mutex_lock(&mtx);
        }
        while (active > 0) pthread_cond_wait(&cvDone, &mtx);
        pthread_mutex_unlock(&mtx);
    }
};