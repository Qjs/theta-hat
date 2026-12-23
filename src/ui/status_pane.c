#include "ui/status_pane.h"
#include "ui/editor.h"
#include "ui/theme.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

void pe_status_fit(PeSession *s) {
    pe_editor_flush(s);
    pe_session_fit(s, NULL);
}

static void messages(const PeDiags *d, UiColor c, bool in_model) {
    char line[320];
    for (int i = 0; i < d->n; i++) {
        const PeDiag *m = &d->items[i];
        igPushID_Int(i);
        if (in_model && m->line > 0) {
            snprintf(line, sizeof line, "Line %d: %s", m->line, m->msg);
            if (ui_link(c, line)) pe_editor_jump(m->line, m->col);
        } else {
            ui_text(c, m->msg);
        }
        igPopID();
    }
    if (d->total > d->n) {
        snprintf(line, sizeof line, "... and %d more.", d->total - d->n);
        ui_text(c, line);
    }
}

/* "Parameters: a, b" for every symbol of a kind. */
static void names(const PeModel *m, const char *title, PeRole role, PeRole also, int output) {
    char line[600];
    int n = snprintf(line, sizeof line, "%s: ", title), count = 0;
    for (int i = 0; i < m->nsym; i++) {
        const PeSymbol *y = &m->sym[i];
        if ((y->role != role && y->role != also) || (output >= 0 && y->is_output != (output == 1))) continue;
        if (n > (int)sizeof line - PE_NAME_CAP - 8) {
            n += snprintf(line + n, sizeof line - (size_t)n, ", ...");
            break;
        }
        n += snprintf(line + n, sizeof line - (size_t)n, "%s%s", count++ ? ", " : "", y->name);
    }
    if (count) ui_text(UI_DIM, line);
}

static void fit_line(PeSession *s, const PeView *v) {
    if (v->started && v->fit_status == PE_FIT_RUNNING) {
        if (igButton("Cancel", (ImVec2_c){0, 0})) {
            pe_session_cancel(s);
            return;
        }
        char line[120];
        snprintf(line, sizeof line, "Fitting: step %d, sum of squares %.6g", v->iterations, v->sse);
        ui_same_line();
        ui_text(UI_DIM, line);
        return;
    }
    const char *why = "";
    const bool ready = pe_session_can_fit(s, &why);
    igBeginDisabled(!ready);
    if (ui_primary_button("Fit")) pe_status_fit(s);
    igEndDisabled();
    ui_same_line();
    igAlignTextToFramePadding();
    ui_text(UI_DIM, ready ? "Ctrl+Enter" : why);
}

static void outcome(const PeView *v) {
    if (v->note[0]) {
        const bool good = v->params && v->fit_status == PE_FIT_CONVERGED;
        const bool neutral = v->started && v->fit_status == PE_FIT_CANCELLED;
        ui_text(good ? UI_OK : neutral ? UI_DIM : v->params ? UI_WARN : UI_ERROR, v->note);
    }
    messages(v->warnings, UI_WARN, false);
    if (!v->params) return;
    char line[200];
    int n = snprintf(line, sizeof line, "Sum of squares %.6g over %d measurements.", v->sse, v->data->nobs);
    if (v->stats && v->stats->df > 0)
        snprintf(line + n, sizeof line - (size_t)n, " Residual standard deviation %.4g, %g degrees of freedom.",
                 sqrt(v->stats->s2), v->stats->df);
    ui_text(UI_DIM, line);
}

void pe_status_pane_draw(PeSession *s) {
    PeView v;
    pe_session_view(s, &v);
    fit_line(s, &v);
    pe_session_view(s, &v); /* the buttons may have changed it */
    outcome(&v);
    igSeparator();
    if (v.model) {
        ui_text(UI_OK, "The model is valid.");
        messages(v.hints, UI_WARN, true);
        names(v.model, "Inputs", PE_INPUT, PE_INPUT, -1);
        names(v.model, "Measured", PE_EQUATION, PE_EQUATION, 1);
        names(v.model, "Worked out", PE_EQUATION, PE_EQUATION, 0);
        names(v.model, v.table->ncol ? "Parameters" : "Parameters or data columns (load data to tell them apart)", PE_PARAM, PE_PARAM_RUN, -1);
        names(v.model, "Fixed", PE_FIXED, PE_FIXED, -1);
    } else if (pe_session_text(s)[0]) {
        messages(v.errors, UI_ERROR, true);
    } else {
        ui_text(UI_DIM, "Type a model above, such as y = a*x + b, or load one from the Examples menu.");
    }
    messages(v.data_errors, UI_ERROR, false);
    if (v.data) {
        for (int e = 0; e < v.model->neq; e++) {
            if (!v.data->skipped[e]) continue;
            char line[160];
            snprintf(line, sizeof line, "%d blank value%s of %s skipped.", v.data->skipped[e], v.data->skipped[e] == 1 ? "" : "s",
                     v.model->sym[v.model->eq_sym[e]].name);
            ui_text(UI_DIM, line);
        }
    }
}
