#include "sym/sym.h"

#include <symengine/derivative.h>
#include <symengine/eval_double.h>
#include <symengine/functions.h>
#include <symengine/logic.h>
#include <symengine/pow.h>
#include <symengine/real_double.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <stdexcept>
#include <string>
#include <tuple>
#include <unordered_map>
#include <vector>

namespace se = SymEngine;
using Expr = se::RCP<const se::Basic>;

namespace {

const double MAX_EXPANDED = 20000;
const double MAX_DEGREE = 4096;
const size_t MAX_TEXT = 20000;

struct Unsupported : std::runtime_error {
    using std::runtime_error::runtime_error;
};
struct TooLong {};

double number_value(const Expr &e) {
    if (se::is_a_Complex(*e) || se::is_a<se::Infty>(*e) || se::is_a<se::NaN>(*e))
        throw Unsupported("part of it has no finite real value");
    const double v = se::eval_double(*e);
    if (!std::isfinite(v)) throw Unsupported("part of it has no finite real value");
    return v;
}

/* ---- syntax tree to SymEngine --------------------------------------------- */

class Lowering {
public:
    explicit Lowering(const PeModel &m) : m_(m), eq_(size_t(m.neq)), eq_degree_(size_t(m.neq)) {}

    Expr equation(int e) {
        const PeProgram &p = *m_.prog;
        const int last = m_.sym[m_.eq_sym[e]].node, first = pe_subtree_first(&p, last);
        std::vector<Expr> v(size_t(last - first + 1));
        std::vector<double> degree(v.size(), 1);
        for (int i = first; i <= last; i++) {
            const PeNode &n = p.nodes[i];
            const size_t k = size_t(i - first);
            const Expr none, &a = n.a >= 0 ? v[size_t(n.a - first)] : none, &b = n.b >= 0 ? v[size_t(n.b - first)] : none,
                             &c = n.c >= 0 ? v[size_t(n.c - first)] : none;
            for (int child : {n.a, n.b, n.c})
                if (child >= 0) degree[k] = std::max(degree[k], degree[size_t(child - first)]);
            if (n.op == PE_POW) v[k] = power(a, b, degree[size_t(n.a - first)], degree[k]);
            else if (n.op == PE_NAME) v[k] = name(n.name, degree[k]);
            else v[k] = operation(n, a, b, c);
        }
        eq_degree_[size_t(e)] = degree.back();
        return eq_[size_t(e)] = v.back();
    }

private:
    const PeModel &m_;
    std::vector<Expr> eq_;
    std::vector<double> eq_degree_;

    static Expr number(double x) {
        if (std::floor(x) == x && std::fabs(x) < 9007199254740992.0) return se::integer((long long)x);
        return se::real_double(x);
    }

    Expr name(int id, double &degree) const {
        const PeSymbol &s = m_.sym[m_.by_name[id]];
        if (s.role == PE_FIXED) return number(s.fixed);
        if (s.role != PE_EQUATION) return se::symbol(s.name);
        degree = eq_degree_[size_t(s.slot)];
        return eq_[size_t(s.slot)];
    }

    /* SymEngine multiplies out whole-number powers of numbers exactly, so 9^9^9 or a tower of
     * powers would run forever. Beyond a modest size, switch the exponent to floating point. */
    static Expr power(const Expr &base, const Expr &exponent, double base_degree, double &degree) {
        if (se::is_a_Number(*exponent) && se::is_a_Number(*base)) {
            const double x = number_value(base), y = number_value(exponent), r = std::pow(x, y);
            if (!std::isfinite(r)) throw Unsupported("part of it has no finite real value");
            const bool whole = se::is_a<se::Integer>(*base) && se::is_a<se::Integer>(*exponent);
            if (!whole || std::fabs(y) > 64 || std::fabs(r) >= 9007199254740992.0) return number(r);
        }
        if (se::is_a<se::Integer>(*exponent)) {
            const double y = number_value(exponent);
            degree = std::max(1.0, std::fabs(y)) * base_degree;
            if (std::fabs(y) > 64 || degree > MAX_DEGREE) {
                degree = 1;
                return se::pow(base, se::real_double(y));
            }
        }
        return se::pow(base, exponent);
    }

    static Expr choose(const se::RCP<const se::Boolean> &when, const Expr &a, const Expr &b) {
        if (se::eq(*when, *se::boolTrue)) return a;
        if (se::eq(*when, *se::boolFalse)) return b;
        return se::piecewise({{a, when}, {b, se::boolTrue}});
    }

    static Expr operation(const PeNode &n, const Expr &a, const Expr &b, const Expr &c) {
        switch (n.op) {
        case PE_NUM: return number(n.num);
        case PE_NEG: return se::neg(a);
        case PE_ADD: return se::add(a, b);
        case PE_SUB: return se::sub(a, b);
        case PE_MUL: return se::mul(a, b);
        case PE_DIV:
            if (se::is_a_Number(*b) && number_value(b) == 0) throw Unsupported("it divides by zero");
            return se::div(a, b);
        case PE_EXP: return se::exp(a);
        case PE_LOG: return se::log(a);
        case PE_LOG10: return se::div(se::log(a), se::log(se::integer(10)));
        case PE_SQRT: return se::sqrt(a);
        case PE_SIN: return se::sin(a);
        case PE_COS: return se::cos(a);
        case PE_TAN: return se::tan(a);
        case PE_TANH: return se::tanh(a);
        case PE_ABS: return choose(se::Lt(a, se::integer(0)), se::neg(a), a);
        case PE_MIN: return choose(se::Lt(a, b), a, b);
        case PE_MAX: return choose(se::Lt(b, a), a, b);
        case PE_LT: return se::Lt(a, b);
        case PE_LE: return se::Le(a, b);
        case PE_GT: return se::Lt(b, a);
        case PE_GE: return se::Le(b, a);
        case PE_IF: return choose(se::rcp_static_cast<const se::Boolean>(a), b, c);
        case PE_NAME:
        case PE_POW: break;
        }
        throw Unsupported("it uses an operation that is not available");
    }
};

/* ---- SymEngine to tape ----------------------------------------------------- */

class TapeBuilder {
public:
    explicit TapeBuilder(const PeModel &m) : nin_(m.ninput + m.nparam) {
        for (int i = 0; i < m.nsym; i++) {
            const PeSymbol &s = m.sym[i];
            if (s.role == PE_INPUT) in_[s.name] = s.slot;
            if (s.role == PE_PARAM || s.role == PE_PARAM_RUN) in_[s.name] = m.ninput + s.slot;
        }
    }

    void add_output(const Expr &e, bool derivative) {
        derivative_ = derivative;
        out_.push_back(emit(e));
    }

    bool finish(PeTape *t) const {
        std::memset(t, 0, sizeof *t);
        t->nin = nin_;
        t->nconst = int(consts_.size());
        t->nins = int(ins_.size());
        t->nout = int(out_.size());
        t->consts = static_cast<double *>(std::malloc((consts_.size() + 1) * sizeof(double)));
        t->ins = static_cast<PeIns *>(std::malloc((ins_.size() + 1) * sizeof(PeIns)));
        t->out = static_cast<int *>(std::malloc((out_.size() + 1) * sizeof(int)));
        if (!t->consts || !t->ins || !t->out) {
            pe_tape_free(t);
            return false;
        }
        std::copy(consts_.begin(), consts_.end(), t->consts);
        for (size_t i = 0; i < ins_.size(); i++)
            t->ins[i] = PeIns{ins_[i].op, place(ins_[i].a), place(ins_[i].b), place(ins_[i].c)};
        for (size_t i = 0; i < out_.size(); i++) t->out[i] = place(out_[i]);
        return true;
    }

private:
    /* While building: inputs are 0.., constants CONST.., instructions INS... */
    enum { CONST = 1 << 28, INS = 1 << 29 };
    int nin_;
    bool derivative_ = false;
    std::map<std::string, int> in_;
    std::vector<double> consts_;
    std::vector<PeIns> ins_;
    std::vector<int> out_;
    std::map<std::tuple<int, int, int, int>, int> known_;
    std::unordered_map<Expr, int, se::RCPBasicHash, se::RCPBasicKeyEq> done_[2];

    int place(int r) const {
        if (r >= INS) return nin_ + int(consts_.size()) + r - INS;
        if (r >= CONST) return nin_ + r - CONST;
        return r;
    }

    int constant(double v) {
        for (size_t i = 0; i < consts_.size(); i++)
            if (std::memcmp(&consts_[i], &v, sizeof v) == 0) return CONST + int(i);
        consts_.push_back(v);
        return CONST + int(consts_.size()) - 1;
    }
    bool is_constant(int r) const { return r >= CONST && r < INS; }
    double constant_value(int r) const { return consts_[size_t(r - CONST)]; }

    /* Identical instructions are emitted once, which shares work between a value and its derivatives. */
    int ins(PeTapeOp op, int a, int b = 0, int c = 0) {
        if ((op == PE_T_ADD || op == PE_T_MUL) && b < a) std::swap(a, b);
        const auto key = std::make_tuple(int(op), a, b, c);
        const auto found = known_.find(key);
        if (found != known_.end()) return found->second;
        ins_.push_back(PeIns{uint8_t(op), a, b, c});
        return known_[key] = INS + int(ins_.size()) - 1;
    }

    int emit(const Expr &e) {
        auto &done = done_[derivative_];
        const auto found = done.find(e);
        if (found != done.end()) return found->second;
        const int r = emit_new(e);
        done[e] = r;
        return r;
    }

    int power(const Expr &base, const Expr &exponent) {
        if (se::eq(*base, *se::E)) return ins(PE_T_EXP, emit(exponent));
        if (se::is_a_Number(*exponent)) return number_power(emit(base), number_value(exponent));
        const int b = emit(base);
        return ins(PE_T_POW, b, emit(exponent));
    }

    int number_power(int b, double e) {
        if (e < 0) return ins(PE_T_DIV, constant(1), number_power(b, -e));
        if (e == 1) return b;
        if (e == 0.5) return ins(PE_T_SQRT, b);
        if (e == 2) return ins(PE_T_MUL, b, b);
        if (e == 3) return ins(PE_T_MUL, ins(PE_T_MUL, b, b), b);
        return ins(PE_T_POW, b, constant(e));
    }

    /* Differentiating (D*x)^0.5 by D leaves x*(D*x)^-0.5, which is 0/0 at x = 0. Write it as
     * (D*x)^0.5/D by moving one power of the base into the other factors, where x cancels. */
    static void cancel_base(se::vec_basic &args) {
        for (size_t i = 0; i < args.size(); i++) {
            if (!se::is_a<se::Pow>(*args[i])) continue;
            const auto parts = args[i]->get_args();
            const Expr base = parts[0], exponent = parts[1];
            if (!se::is_a<se::Mul>(*base) || !se::is_a_Number(*exponent) || number_value(exponent) >= 0) continue;
            bool shared = false;
            for (const Expr &f : base->get_args())
                for (size_t j = 0; j < args.size() && !se::is_a_Number(*f); j++) shared = shared || (j != i && se::eq(*args[j], *f));
            if (!shared) continue;
            Expr rest = se::one;
            for (size_t j = 0; j < args.size(); j++)
                if (j != i) rest = se::mul(rest, args[j]);
            rest = se::div(rest, base);
            const Expr raised = se::pow(base, se::add(exponent, se::one));
            args = se::is_a<se::Mul>(*rest) ? rest->get_args() : se::vec_basic{rest};
            args.push_back(raised);
            return;
        }
    }

    int product(se::vec_basic args) {
        if (derivative_) cancel_base(args);
        int top = -1, bottom = -1;
        const auto times = [this](int &acc, int r) { acc = acc < 0 ? r : ins(PE_T_MUL, acc, r); };
        if (derivative_) {
            /* b^e * log(b) appears when differentiating by an exponent. Its limit at b = 0 is 0,
             * but multiplying the two factors separately gives 0 * infinity. */
            for (size_t i = 0; i < args.size(); i++) {
                if (args[i].is_null() || !se::is_a<se::Log>(*args[i])) continue;
                const Expr b = args[i]->get_args()[0];
                for (size_t j = 0; j < args.size(); j++) {
                    if (j == i || args[j].is_null()) continue;
                    Expr exponent;
                    if (se::eq(*args[j], *b)) exponent = se::one;
                    else if (se::is_a<se::Pow>(*args[j]) && se::eq(*args[j]->get_args()[0], *b))
                        exponent = args[j]->get_args()[1];
                    if (exponent.is_null()) continue;
                    const int rb = emit(b);
                    times(top, ins(PE_T_POWLOG, rb, emit(exponent)));
                    args[i] = args[j] = Expr();
                    break;
                }
            }
        }
        for (const Expr &a : args) {
            if (a.is_null()) continue;
            if (se::is_a<se::Pow>(*a)) {
                const auto parts = a->get_args();
                if (se::is_a_Number(*parts[1]) && !se::eq(*parts[0], *se::E)) {
                    const double e = number_value(parts[1]);
                    if (e < 0) {
                        times(bottom, number_power(emit(parts[0]), -e));
                        continue;
                    }
                }
            }
            times(top, emit(a));
        }
        if (top < 0) top = constant(1);
        return bottom < 0 ? top : ins(PE_T_DIV, top, bottom);
    }

    int emit_new(const Expr &e) {
        if (se::is_a_Number(*e) || se::is_a<se::Constant>(*e) || se::is_a<se::Infty>(*e) || se::is_a<se::NaN>(*e))
            return constant(number_value(e));
        if (se::is_a<se::Symbol>(*e)) return in_.at(se::down_cast<const se::Symbol &>(*e).get_name());
        if (se::is_a<se::BooleanAtom>(*e)) return constant(se::eq(*e, *se::boolTrue) ? 1 : 0);
        if (se::is_a<se::Piecewise>(*e)) {
            const auto &parts = se::down_cast<const se::Piecewise &>(*e).get_vec();
            int r = emit(parts.back().first);
            for (size_t i = parts.size() - 1; i-- > 0;) {
                const int when = emit(parts[i].second), then = emit(parts[i].first);
                r = ins(PE_T_SELECT, when, then, r);
            }
            return r;
        }
        const auto args = e->get_args();
        if (se::is_a<se::Add>(*e)) {
            int r = emit(args[0]);
            for (size_t i = 1; i < args.size(); i++) r = ins(PE_T_ADD, r, emit(args[i]));
            return r;
        }
        if (se::is_a<se::Mul>(*e)) return product(args);
        if (se::is_a<se::Pow>(*e)) return power(args[0], args[1]);
        if (se::is_a<se::StrictLessThan>(*e) || se::is_a<se::LessThan>(*e)) {
            const int a = emit(args[0]), b = emit(args[1]);
            return ins(se::is_a<se::LessThan>(*e) ? PE_T_LE : PE_T_LT, a, b);
        }
        if (se::is_a<se::Log>(*e)) return function(PE_T_LOG, args[0]);
        if (se::is_a<se::Sin>(*e)) return ins(PE_T_SIN, emit(args[0]));
        if (se::is_a<se::Cos>(*e)) return ins(PE_T_COS, emit(args[0]));
        if (se::is_a<se::Tan>(*e)) return ins(PE_T_TAN, emit(args[0]));
        if (se::is_a<se::Tanh>(*e)) return ins(PE_T_TANH, emit(args[0]));
        throw Unsupported("SymEngine produced a form this app cannot evaluate");
    }

    int function(PeTapeOp op, const Expr &arg) {
        const int a = emit(arg);
        if (op == PE_T_LOG && is_constant(a)) return constant(std::log(constant_value(a)));
        return ins(op, a);
    }
};

/* ---- SymEngine to model text ------------------------------------------------ */

class Printer {
public:
    std::string print(const Expr &e) { return text(e).s; }

private:
    enum { SUM = 1, PRODUCT = 2, ATOM = 3 };
    struct Text {
        std::string s;
        int level;
    };
    std::unordered_map<Expr, Text, se::RCPBasicHash, se::RCPBasicKeyEq> done_;

    static std::string decimal(double v) {
        char buf[40];
        std::snprintf(buf, sizeof buf, "%.15g", v);
        if (std::strtod(buf, nullptr) != v) std::snprintf(buf, sizeof buf, "%.17g", v);
        return buf;
    }
    std::string in(const Expr &e, int level) {
        const Text t = text(e);
        return t.level < level ? "(" + t.s + ")" : t.s;
    }
    Text text(const Expr &e) {
        const auto found = done_.find(e);
        if (found != done_.end()) return found->second;
        Text t = fresh(e);
        if (t.s.size() > MAX_TEXT) throw TooLong();
        done_.emplace(e, t);
        return t;
    }
    std::string power(const Expr &base, const Expr &exponent) {
        if (se::eq(*base, *se::E)) return "exp(" + print(exponent) + ")";
        if (se::eq(*exponent, *se::one)) return in(base, ATOM);
        if (se::is_a_Number(*exponent) && number_value(exponent) == 0.5) return "sqrt(" + print(base) + ")";
        return in(base, ATOM) + "^" + in(exponent, ATOM);
    }
    Text product(const se::vec_basic &args) {
        std::vector<std::string> top, bottom;
        bool negative = false;
        for (const Expr &a : args) {
            if (se::is_a_Number(*a)) {
                negative = number_value(a) < 0;
                const Expr size = negative ? se::neg(a) : a;
                if (se::is_a<se::Rational>(*size)) {
                    const auto &q = se::down_cast<const se::Rational &>(*size);
                    if (!se::eq(*q.get_num(), *se::one)) top.insert(top.begin(), q.get_num()->__str__());
                    bottom.insert(bottom.begin(), q.get_den()->__str__());
                } else if (!se::eq(*size, *se::one)) {
                    top.insert(top.begin(), print(size));
                }
                continue;
            }
            if (se::is_a<se::Pow>(*a)) {
                const auto parts = a->get_args();
                if (se::is_a_Number(*parts[1]) && !se::eq(*parts[0], *se::E) && number_value(parts[1]) < 0) {
                    bottom.push_back(power(parts[0], se::neg(parts[1])));
                    continue;
                }
            }
            top.push_back(in(a, PRODUCT));
        }
        const auto numeric_first = [](const std::string &x, const std::string &y) {
            const bool nx = std::isdigit((unsigned char)x[0]) != 0, ny = std::isdigit((unsigned char)y[0]) != 0;
            return nx != ny ? nx : x < y;
        };
        std::sort(top.begin(), top.end(), numeric_first);
        std::sort(bottom.begin(), bottom.end(), numeric_first);
        const auto join = [](const std::vector<std::string> &v) {
            std::string s;
            for (const auto &x : v) s += (s.empty() ? "" : "*") + x;
            return s;
        };
        std::string s = top.empty() ? "1" : join(top);
        if (!bottom.empty()) s += "/" + (bottom.size() > 1 ? "(" + join(bottom) + ")" : bottom[0]);
        return {(negative ? "-" : "") + s, negative ? SUM : PRODUCT};
    }
    Text fresh(const Expr &e) {
        if (se::is_a<se::Integer>(*e)) return {e->__str__(), number_value(e) < 0 ? SUM : ATOM};
        if (se::is_a<se::Rational>(*e)) return product({e});
        if (se::is_a_Number(*e) || se::is_a<se::Constant>(*e) || se::is_a<se::Infty>(*e)) {
            const double v = number_value(e);
            return {decimal(v), v < 0 ? SUM : ATOM};
        }
        if (se::is_a<se::Symbol>(*e)) return {se::down_cast<const se::Symbol &>(*e).get_name(), ATOM};
        if (se::is_a<se::Piecewise>(*e)) {
            const auto &parts = se::down_cast<const se::Piecewise &>(*e).get_vec();
            std::string s = print(parts.back().first);
            for (size_t i = parts.size() - 1; i-- > 0;)
                s = "if(" + print(parts[i].second) + ", " + print(parts[i].first) + ", " + s + ")";
            return {s, ATOM};
        }
        const auto args = e->get_args();
        if (se::is_a<se::Add>(*e)) {
            std::vector<std::string> terms;
            for (const Expr &a : args) terms.push_back(print(a));
            std::sort(terms.begin(), terms.end(), [](const std::string &x, const std::string &y) {
                return (x[0] == '-') != (y[0] == '-') ? y[0] == '-' : x < y;
            });
            std::string s;
            for (const auto &t : terms) s += s.empty() ? t : t[0] == '-' ? " - " + t.substr(1) : " + " + t;
            return {s, SUM};
        }
        if (se::is_a<se::Mul>(*e)) return product(args);
        if (se::is_a<se::Pow>(*e)) {
            if (se::is_a_Number(*args[1]) && !se::eq(*args[0], *se::E) && number_value(args[1]) < 0) return product({e});
            const bool call = se::eq(*args[0], *se::E) || (se::is_a_Number(*args[1]) && number_value(args[1]) == 0.5);
            return {power(args[0], args[1]), call ? ATOM : PRODUCT};
        }
        if (se::is_a<se::StrictLessThan>(*e)) return {print(args[0]) + " < " + print(args[1]), 0};
        if (se::is_a<se::LessThan>(*e)) return {print(args[0]) + " <= " + print(args[1]), 0};
        const char *f = se::is_a<se::Log>(*e)    ? "log"
                        : se::is_a<se::Sin>(*e)  ? "sin"
                        : se::is_a<se::Cos>(*e)  ? "cos"
                        : se::is_a<se::Tan>(*e)  ? "tan"
                        : se::is_a<se::Tanh>(*e) ? "tanh"
                                                 : nullptr;
        if (!f) throw Unsupported("SymEngine produced a form this app cannot show");
        return {std::string(f) + "(" + print(args[0]) + ")", ATOM};
    }
};

char *copy_text(const std::string &s) {
    char *c = static_cast<char *>(std::malloc(s.size() + 1));
    if (!c) throw std::bad_alloc();
    std::memcpy(c, s.c_str(), s.size() + 1);
    return c;
}

/* Size of every equation once the ones it uses are written out in full. */
bool small_enough(const PeModel &m) {
    std::vector<double> size(size_t(m.neq), 0);
    double total = 0;
    for (int e = 0; e < m.neq; e++) {
        const int last = m.sym[m.eq_sym[e]].node;
        for (int i = pe_subtree_first(m.prog, last); i <= last; i++) {
            const PeNode &n = m.prog->nodes[i];
            const PeSymbol *s = n.op == PE_NAME ? &m.sym[m.by_name[n.name]] : nullptr;
            size[size_t(e)] += s && s->role == PE_EQUATION ? size[size_t(s->slot)] : 1;
        }
        total += size[size_t(e)];
    }
    return total <= MAX_EXPANDED;
}

} // namespace

extern "C" bool pe_sym_compile(const PeModel *m, PeTape *tape, char ***deriv_text, PeDiags *d) {
    std::memset(tape, 0, sizeof *tape);
    if (deriv_text) *deriv_text = nullptr;
    const int ntext = m->neq * m->nparam;
    char **text = nullptr;
    const PeSymbol *current = nullptr;
    try {
        if (!small_enough(*m)) {
            pe_diag_add(d, 0, 0, 0, "The model is too large once its equations are combined. Reuse sub-equations fewer times.");
            return false;
        }
        if (deriv_text) {
            text = static_cast<char **>(std::calloc(size_t(ntext) + 1, sizeof *text));
            if (!text) throw std::bad_alloc();
        }
        Lowering lower(*m);
        TapeBuilder builder(*m);
        for (int e = 0; e < m->neq; e++) {
            current = &m->sym[m->eq_sym[e]];
            const Expr value = lower.equation(e);
            builder.add_output(value, false);
            for (int k = 0; k < m->nparam; k++) {
                const Expr slope = value->diff(se::symbol(m->sym[m->param_sym[k]].name));
                builder.add_output(slope, true);
                if (!text) continue;
                std::string s;
                try {
                    s = Printer().print(slope);
                } catch (const TooLong &) {
                    s = "(too long to show)";
                }
                text[e * m->nparam + k] = copy_text(s);
            }
        }
        if (!builder.finish(tape)) throw std::bad_alloc();
        if (deriv_text) *deriv_text = text;
        return true;
    } catch (const Unsupported &x) {
        pe_diag_add(d, current ? current->line : 0, current ? current->col : 0, current ? int(std::strlen(current->name)) : 0,
                    "%s cannot be used: %s.", current ? current->name : "The model", x.what());
    } catch (const std::bad_alloc &) {
        pe_diag_add(d, 0, 0, 0, "There is not enough memory for this model.");
    } catch (...) {
        pe_diag_add(d, current ? current->line : 0, current ? current->col : 0, current ? int(std::strlen(current->name)) : 0,
                    "%s cannot be differentiated. Check it for values that are undefined.", current ? current->name : "The model");
    }
    pe_sym_free_text(text, ntext);
    pe_tape_free(tape);
    return false;
}

extern "C" void pe_sym_free_text(char **text, int n) {
    if (!text) return;
    for (int i = 0; i < n; i++) std::free(text[i]);
    std::free(text);
}

extern "C" bool pe_sym_crosscheck(const PeModel *m, const PeTape *t, const double *in, int *bad_eq, int *bad_node) {
    *bad_node = -1;
    try {
        std::vector<double> values(size_t(m->prog->nname) + 1, 0), out(size_t(t->nout) + 1), reg(size_t(pe_tape_nreg(t)) + 1);
        std::vector<char> undefined(size_t(m->neq) + 1, 0);
        for (int n = 0; n < m->prog->nname; n++) {
            if (m->by_name[n] < 0) continue;
            const PeSymbol &s = m->sym[m->by_name[n]];
            if (s.role == PE_INPUT) values[size_t(n)] = in[s.slot];
            else if (s.role == PE_FIXED) values[size_t(n)] = s.fixed;
            else if (s.role != PE_EQUATION) values[size_t(n)] = in[m->ninput + s.slot];
        }
        std::vector<int> name_of(size_t(m->nsym) + 1);
        for (int n = 0; n < m->prog->nname; n++)
            if (m->by_name[n] >= 0) name_of[size_t(m->by_name[n])] = n;
        pe_tape_eval(t, in, out.data(), reg.data());
        for (int e = 0; e < m->neq; e++) {
            const PeSymbol &s = m->sym[m->eq_sym[e]];
            double v = 0, scale = 0;
            int bad = -1;
            for (int i = pe_subtree_first(m->prog, s.node); i <= s.node; i++) {
                const PeNode &n = m->prog->nodes[i];
                if (n.op != PE_NAME) continue;
                const PeSymbol &u = m->sym[m->by_name[n.name]];
                if (u.role == PE_EQUATION && undefined[size_t(u.slot)]) values[size_t(n.name)] = NAN;
            }
            const bool defined = pe_direct_eval_scaled(m->prog, s.node, values.data(), &v, &bad, &scale);
            const double got = out[size_t(e * (1 + m->nparam))];
            if (!defined) {
                undefined[size_t(e)] = 1;
                if (!std::isfinite(got)) continue;
                *bad_eq = e;
                *bad_node = bad;
                return false;
            }
            values[size_t(name_of[size_t(m->eq_sym[e])])] = v;
            if (std::isinf(v) && got == v) continue;
            if (std::isinf(v)) {
                *bad_eq = e;
                *bad_node = s.node;
                return false;
            }
            if (!(std::fabs(got - v) <= 1e-9 * std::fabs(v) + 1e-12 * (1 + scale))) {
                *bad_eq = e;
                return false;
            }
        }
        return true;
    } catch (...) {
        *bad_eq = 0;
        return false;
    }
}
