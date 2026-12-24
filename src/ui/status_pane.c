#include "ui/status_pane.h"
#include "ui/app.h"
#include "report.h"
#include "ui/data_pane.h"
#include "ui/editor.h"
#include "ui/help.h"
#include "ui/theme.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

void pe_status_fit(PeSession *s) {
    pe_editor_flush(s);
    pe_session_fit(s, NULL);
}

static void model_messages(const PeDiags *d, UiColor c) {
    const int i = pe_help_messages(d, c, "Line");
    if (i >= 0) pe_editor_jump(d->items[i].line, d->items[i].col);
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

static UiColor outcome_color(const PeView *v) {
    if (v->params) return v->fit_status == PE_FIT_CONVERGED ? UI_OK : UI_WARN;
    return v->started && v->fit_status == PE_FIT_CANCELLED ? UI_DIM : UI_ERROR;
}

/* As much as fits on the line. A tap shows the rest, which stands below the model. */
static void short_text(UiColor c, const char *text) {
    char line[160];
    const f32 room = igGetContentRegionAvail().x;
    snprintf(line, sizeof line, "%s", text);
    for (size_t n = strlen(line); n && igCalcTextSize(line, NULL, false, -1).x > room;) {
        while (n && line[n - 1] != ' ') n--;
        while (n && line[n - 1] == ' ') n--;
        snprintf(line + n, sizeof line - n, " ...");
    }
    ui_text(c, line);
    if (igIsItemClicked(ImGuiMouseButton_Left)) pe_app_show(PE_PANE_MODEL);
}

static void fit_line(PeSession *s, const PeView *v) {
    if (v->started && v->fit_status == PE_FIT_RUNNING) {
        if (igButton("Cancel", (ImVec2_c){0, 0})) {
            pe_session_cancel(s);
            return;
        }
        char line[120];
        if (v->model->by_column) snprintf(line, sizeof line, "Fitting: step %d", v->iterations);
        else snprintf(line, sizeof line, "Fitting: step %d, sum of squares %.6g", v->iterations, v->sse);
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
    if (!ui_compact()) ui_text(UI_DIM, ready ? "Ctrl+Enter" : why);
    else if (v->note[0]) short_text(outcome_color(v), v->note);
    else short_text(UI_DIM, ready ? "Ready to fit." : why);
}

void pe_status_fit_line(PeSession *s) {
    PeView v;
    pe_session_view(s, &v);
    fit_line(s, &v);
}

static void outcome(const PeView *v) {
    if (v->note[0]) ui_text(outcome_color(v), v->note);
    pe_help_messages(v->warnings, UI_WARN, NULL);
    if (v->saved_note[0]) ui_text(v->saved_differs ? UI_WARN : UI_DIM, v->saved_note);
    if (!v->params) return;
    char line[200];
    const bool likely = v->model->objective != PE_LEAST_SQUARES; /* its scatter is among the results */
    char likelihood[100];
    if (pe_report_likelihood(v, likelihood, sizeof likelihood)) {
        if (likely) snprintf(line, sizeof line, "%s over %d measurements.", likelihood, v->data->nobs);
        else snprintf(line, sizeof line, "%s.", likelihood);
        ui_text(UI_DIM, line);
    }
    if (likely) return;
    if (v->model->by_column) {
        snprintf(line, sizeof line, "%d measurements, each column weighted by its own scatter.", v->data->nobs);
        ui_text(UI_DIM, line);
        for (int eq = 0; eq < v->model->neq; eq++)
            if (pe_report_column_sd(v, eq, line, sizeof line)) ui_text(UI_DIM, line);
        return;
    }
    int n = snprintf(line, sizeof line, "Sum of squares %.6g over %d measurements.", v->sse, v->data->nobs);
    if (v->stats && v->stats->df > 0)
        snprintf(line + n, sizeof line - (size_t)n, " Residual standard deviation %.4g, %g degrees of freedom.",
                 sqrt(v->stats->s2), v->stats->df);
    ui_text(UI_DIM, line);
}

void pe_status_pane_draw(PeSession *s) {
    PeView v;
    pe_session_view(s, &v);
    if (!ui_compact()) { /* where the bottom of the window has it */
        fit_line(s, &v);
        pe_session_view(s, &v); /* the buttons may have changed it */
    }
    outcome(&v);
    if (!ui_compact() || v.note[0] || v.params) igSeparator();
    if (v.model) {
        ui_text(UI_OK, "The model is valid.");
        model_messages(v.hints, UI_WARN);
        names(v.model, "Inputs", PE_INPUT, PE_INPUT, -1);
        names(v.model, "Measured", PE_EQUATION, PE_EQUATION, 1);
        names(v.model, "Worked out", PE_EQUATION, PE_EQUATION, 0);
        names(v.model, v.table->ncol ? "Parameters" : "Parameters or data columns (load data to tell them apart)", PE_PARAM, PE_PARAM_RUN, -1);
        names(v.model, "Fixed", PE_FIXED, PE_FIXED, -1);
    } else if (pe_session_text(s)[0]) {
        model_messages(v.errors, UI_ERROR);
    } else {
        ui_text(UI_DIM, "Type a model above, such as y = a*x + b, or load one from the Examples menu.");
    }
    const int cell = pe_help_messages(v.data_errors, UI_ERROR, ""); /* these say where in words */
    if (cell >= 0) pe_data_pane_show(v.data_errors->items[cell].line, v.data_errors->items[cell].col);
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
