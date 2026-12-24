#include "core/job.h"
#include "core/likelihood.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/* The block: counts, then the lists they count, each value as it is in memory. */
enum { MAGIC = 0x7e7a0002 }; /* the last digits count versions */
typedef struct {
    int magic, objective, by_column, method;
    int ninput, nparam, neq;
    int nconst, nins, nout;
    int nrow, nobs, nrun, nfree;
    u64 seed;
    f64 s2, df;
} Head;

/* ---- writing ------------------------------------------------------------------ */

typedef struct {
    u8 *at; /* NULL while only counting */
    size_t n;
} Out;

static void put(Out *o, const void *v, size_t size) {
    if (o->at && size) memcpy(o->at + o->n, v, size);
    o->n += size;
}
static void put_int(Out *o, int v) { put(o, &v, sizeof v); }

static void write_all(Out *o, const Head *h, const PeProblem *p, const f64 *x, const f64 *lo, const f64 *hi, const PeStats *s) {
    const PeModel *m = p->m;
    const PeTape *t = p->t;
    const PeDataset *d = p->s;
    const size_t n = (size_t)h->nfree, rows = (size_t)h->nrow, obs = (size_t)h->nobs;
    put(o, h, sizeof *h);
    for (int i = 0; i < m->nparam; i++) put_int(o, m->sym[m->param_sym[i]].role == PE_PARAM_RUN);
    for (int i = 0; i < m->neq; i++) put_int(o, pe_equation_measured(m, i));
    put(o, t->consts, (size_t)t->nconst * sizeof *t->consts);
    for (int i = 0; i < t->nins; i++) {
        put_int(o, t->ins[i].op);
        put_int(o, t->ins[i].a);
        put_int(o, t->ins[i].b);
        put_int(o, t->ins[i].c);
    }
    put(o, t->out, (size_t)t->nout * sizeof *t->out);
    put(o, d->in, rows * (size_t)m->ninput * sizeof *d->in);
    put(o, d->row_run, rows * sizeof *d->row_run);
    put(o, d->obs_row, obs * sizeof *d->obs_row);
    put(o, d->obs_eq, obs * sizeof *d->obs_eq);
    put(o, d->obs_y, obs * sizeof *d->obs_y);
    put(o, d->obs_w, obs * sizeof *d->obs_w);
    const f64 below = -INFINITY, above = INFINITY;
    put(o, x, n * sizeof *x);
    for (size_t i = 0; i < n; i++) put(o, lo ? &lo[i] : &below, sizeof below);
    for (size_t i = 0; i < n; i++) put(o, hi ? &hi[i] : &above, sizeof above);
    put(o, s->cov, n * n * sizeof *s->cov);
}

u8 *pe_job_write(const PeProblem *p, const f64 *x, const f64 *lo, const f64 *hi, const PeStats *s, const PeBootOptions *o, size_t *len) {
    Head h;
    memset(&h, 0, sizeof h); /* the gaps too */
    h.magic = MAGIC;
    h.objective = (int)p->m->objective;
    h.by_column = p->m->by_column;
    h.method = (int)o->method;
    h.ninput = p->m->ninput;
    h.nparam = p->m->nparam;
    h.neq = p->m->neq;
    h.nconst = p->t->nconst;
    h.nins = p->t->nins;
    h.nout = p->t->nout;
    h.nrow = p->s->nrow;
    h.nobs = p->s->nobs;
    h.nrun = p->s->nrun;
    h.nfree = pe_problem_nfree(p);
    h.seed = o->seed;
    h.s2 = s->s2;
    h.df = s->df;
    Out out = {0};
    write_all(&out, &h, p, x, lo, hi, s);
    *len = out.n;
    out.at = malloc(out.n);
    out.n = 0;
    if (out.at) write_all(&out, &h, p, x, lo, hi, s);
    return out.at;
}

/* ---- reading ------------------------------------------------------------------ */

struct PeJob {
    PeModel model; /* only what a refit asks for: roles, no program and no real names */
    PeTape tape;
    PeDataset data;
    PeStats stats;
    f64 *x, *lo, *hi;
    PeBoot *boot;
};

typedef struct {
    const u8 *at;
    size_t left;
    bool ok;
} In;

/* n values of a kind in memory of their own, which is never larger than the block. */
static void *take(In *in, int n, size_t size) {
    if (!in->ok || n < 0 || (size_t)n > in->left / size) return in->ok = false, NULL;
    const size_t bytes = (size_t)n * size;
    void *v = malloc(bytes + 1);
    if (!v) return in->ok = false, NULL;
    if (bytes) memcpy(v, in->at, bytes);
    in->at += bytes;
    in->left -= bytes;
    return v;
}
static int take_int(In *in, int least, int most) {
    int v = least;
    if (in->left < sizeof v) return in->ok = false, least;
    memcpy(&v, in->at, sizeof v);
    in->at += sizeof v;
    in->left -= sizeof v;
    if (v < least || v > most) return in->ok = false, least;
    return v;
}

static bool all_within(const int *v, int n, int end) {
    for (int i = 0; i < n; i++)
        if (v[i] < 0 || v[i] >= end) return false;
    return true;
}
static bool all_finite(const f64 *v, int n) {
    for (int i = 0; i < n; i++)
        if (!isfinite(v[i])) return false;
    return true;
}

static void read_model(In *in, const Head *h, PeModel *m) {
    m->objective = (PeObjective)h->objective;
    m->weight_column = -1;
    m->by_column = h->by_column;
    m->ninput = h->ninput;
    m->nparam = h->nparam;
    m->neq = h->neq;
    m->nsym = h->nparam + h->neq;
    m->sym = calloc((size_t)m->nsym + 1, sizeof *m->sym);
    if (!m->sym) {
        in->ok = false;
        return;
    }
    for (int i = 0; i < m->nsym && in->ok; i++) {
        PeSymbol *s = &m->sym[i];
        const bool parameter = i < m->nparam, yes = take_int(in, 0, 1);
        s->name[0] = '?';
        s->column = -1;
        s->slot = parameter ? i : i - m->nparam;
        s->role = !parameter ? PE_EQUATION : yes ? PE_PARAM_RUN : PE_PARAM;
        s->is_output = !parameter && yes;
        if (parameter) m->param_sym[i] = i;
        else m->eq_sym[i - m->nparam] = i;
        m->noutput += s->is_output;
    }
}

static void read_tape(In *in, const Head *h, PeTape *t) {
    t->nin = h->ninput + h->nparam;
    t->nconst = h->nconst;
    t->nins = h->nins;
    t->nout = h->nout;
    t->consts = take(in, h->nconst, sizeof *t->consts);
    if (!in->ok || h->nins < 0 || (size_t)h->nins > in->left / (4 * sizeof(int))) {
        in->ok = false;
        return;
    }
    t->ins = calloc((size_t)h->nins + 1, sizeof *t->ins);
    in->ok = t->ins != NULL;
    for (int i = 0; i < h->nins && in->ok; i++) {
        t->ins[i].op = (u8)take_int(in, 0, PE_T_COUNT - 1);
        t->ins[i].a = take_int(in, 0, 1 << 30);
        t->ins[i].b = take_int(in, 0, 1 << 30);
        t->ins[i].c = take_int(in, 0, 1 << 30);
    }
    t->out = take(in, h->nout, sizeof *t->out);
    in->ok = in->ok && pe_tape_validate(t);
}

static void read_data(In *in, const Head *h, PeDataset *d) {
    d->nrow = h->nrow;
    d->nobs = h->nobs;
    d->nrun = h->nrun;
    d->ninput = h->ninput;
    d->in = take(in, h->nrow * h->ninput, sizeof *d->in);
    d->row_run = take(in, h->nrow, sizeof *d->row_run);
    d->obs_row = take(in, h->nobs, sizeof *d->obs_row);
    d->obs_eq = take(in, h->nobs, sizeof *d->obs_eq);
    d->obs_y = take(in, h->nobs, sizeof *d->obs_y);
    d->obs_w = take(in, h->nobs, sizeof *d->obs_w);
    if (in->ok) d->run_names = calloc((size_t)h->nrun, sizeof *d->run_names); /* empty, for messages nobody reads */
    in->ok = in->ok && d->run_names && all_within(d->row_run, h->nrow, h->nrun) && all_within(d->obs_row, h->nobs, h->nrow) &&
             all_within(d->obs_eq, h->nobs, h->neq) && all_finite(d->in, h->nrow * h->ninput) && all_finite(d->obs_y, h->nobs) &&
             all_finite(d->obs_w, h->nobs);
    for (int i = 0; i < h->nobs && in->ok; i++)
        in->ok = d->obs_w[i] > 0 && (d->obs_y[i] > 0 || !pe_objective_relative((PeObjective)h->objective));
}

static bool counts_ok(const Head *h) {
    return h->magic == MAGIC && h->objective >= PE_LEAST_SQUARES && h->objective <= PE_GAMMA && (h->by_column == 0 || (h->by_column == 1 && h->objective == PE_LEAST_SQUARES)) && h->method >= PE_BOOT_RESIDUAL &&
           h->method <= PE_BOOT_FITTED && h->ninput >= 0 && h->ninput <= PE_MAX_INPUTS && h->nparam > 0 && h->nparam <= PE_MAX_PARAMS &&
           h->neq > 0 && h->neq <= PE_MAX_EQUATIONS && h->nout == h->neq * (1 + h->nparam) && h->nrow > 0 && h->nrow <= PE_MAX_ROWS &&
           h->nobs > 0 && h->nobs <= h->nrow * h->neq && h->nrun > 0 && h->nrun <= h->nrow && h->nfree > 0 && h->nfree <= PE_MAX_PARAMS &&
           isfinite(h->s2) && h->s2 > 0 && isfinite(h->df) && h->df > 0;
}

PeJob *pe_job_read(const u8 *bytes, size_t len) {
    Head h;
    if (len < sizeof h) return NULL;
    memcpy(&h, bytes, sizeof h);
    PeJob *j = counts_ok(&h) ? calloc(1, sizeof *j) : NULL;
    if (!j) return NULL;
    In in = {bytes + sizeof h, len - sizeof h, true};
    read_model(&in, &h, &j->model);
    if (in.ok) read_tape(&in, &h, &j->tape);
    if (in.ok) read_data(&in, &h, &j->data);
    j->x = take(&in, h.nfree, sizeof *j->x);
    j->lo = take(&in, h.nfree, sizeof *j->lo);
    j->hi = take(&in, h.nfree, sizeof *j->hi);
    j->stats.cov = take(&in, h.nfree * h.nfree, sizeof *j->stats.cov);
    const PeProblem p = {&j->model, &j->tape, &j->data};
    if (in.ok && !in.left && pe_problem_nfree(&p) == h.nfree && all_finite(j->x, h.nfree) && all_finite(j->stats.cov, h.nfree * h.nfree)) {
        PeDiags d;
        pe_diag_clear(&d);
        j->stats.nfree = h.nfree;
        j->stats.nobs = h.nobs;
        j->stats.s2 = h.s2;
        j->stats.df = h.df;
        j->stats.intervals_ok = true;
        /* The helper keeps no refits, so it asks for the fewest. */
        j->boot = pe_boot_begin(&p, j->x, j->lo, j->hi, &j->stats, &(PeBootOptions){(PeBootMethod)h.method, PE_BOOT_LEAST, h.seed}, &d);
    }
    if (j->boot) return j;
    pe_job_free(j);
    return NULL;
}

int pe_job_stride(const PeJob *j) { return 1 + j->stats.nfree; }

void pe_job_run(PeJob *j, int from, int n, f64 *out) {
    const int stride = pe_job_stride(j);
    for (int i = 0; i < n; i++) out[i * stride] = pe_boot_refit(j->boot, from + i, out + i * stride + 1);
}

void pe_job_free(PeJob *j) {
    if (!j) return;
    pe_boot_free(j->boot);
    pe_model_free(&j->model);
    pe_tape_free(&j->tape);
    pe_dataset_free(&j->data);
    free(j->stats.cov);
    free(j->x);
    free(j->lo);
    free(j->hi);
    free(j);
}
