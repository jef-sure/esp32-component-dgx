/*
 * light.c
 *
 *  Light contexts: procedures the program keeps many of, each in a record
 *  of its own memory that holds numbers only, which run on a working
 *  context of the interpreter until a command pauses them, and go on from
 *  there at the next call. The record names the procedure by the number of
 *  its module and its number there, the place its code goes on at, and its
 *  locals in cells; vm.c lays out the frames, writes the cells at a pause
 *  and takes the jumps. A procedure called from C runs the same way, to
 *  its end.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <string.h>

#include "dgx_tcl_priv.h"

/* tells the program that a call is refused: the message, in parts */
#define REFUSE(tcl, ...)                                          \
    do {                                                          \
        const char *const parts_[] = {__VA_ARGS__};               \
        dgxt_refuse(tcl, parts_, sizeof parts_ / sizeof *parts_); \
    } while (0)

/* ---- Procedures --------------------------------------------------------- */

dgx_tcl_proc_t dgx_tcl_proc_find(dgx_tcl_t *tcl, const dgx_tcl_unit_t *unit, const char *name, size_t len)
{
    dgx_tcl_proc_t p  = {0};
    dgxt_module_t *md = dgxt_unit_module(tcl, unit);
    int32_t i = md ? dgxt_unit_proc_find(&md->unit, name, len) : -1;
    if (i >= 0) p.id = dgxt_proc_id(md, (uint32_t)i);
    return p;
}

DGXT_STEP dgx_tcl_proc_t dgx_tcl_proc_at(dgx_tcl_t *tcl, const dgx_tcl_unit_t *unit, uint32_t number)
{
    dgx_tcl_proc_t p  = {0};
    dgxt_module_t *md = dgxt_unit_module(tcl, unit);
    if (md && number < md->unit.head->nprocs) p.id = dgxt_proc_id(md, number);
    return p;
}

/* the module and the number of the procedure of an id; NULL for none */
static dgxt_module_t *proc_of(dgx_tcl_t *tcl, uint32_t id, uint32_t *proc)
{
    dgxt_module_t *md = dgxt_module_numbered(tcl, (id >> 16) - 1u);
    *proc             = id & 0xffffu;
    return md && *proc < md->unit.head->nprocs ? md : NULL;
}

/* ---- Classes ------------------------------------------------------------ */

/* the id of class number of module md, as of a procedure: the number of the module, then that of the class; 0 for none */
static uint32_t class_id(const dgxt_module_t *md, uint32_t number)
{
    return md->number == DGXT_NONE16 ? 0 : ((uint32_t)md->number + 1u) << 16 | number;
}

/* the module and the number of the class of an id; NULL for none */
static dgxt_module_t *class_of(dgx_tcl_t *tcl, uint32_t id, uint32_t *number)
{
    dgxt_module_t *md = id ? dgxt_module_numbered(tcl, (id >> 16) - 1u) : NULL;
    *number           = id & 0xffffu;
    return md && *number < md->unit.head->nclasses ? md : NULL;
}

dgx_tcl_ooclass_t dgx_tcl_class_find(dgx_tcl_t *tcl, const dgx_tcl_unit_t *unit, const char *name, size_t len)
{
    dgx_tcl_ooclass_t k  = {0};
    dgxt_module_t    *md = dgxt_unit_module(tcl, unit);
    for (uint32_t i = 0; md && i < md->unit.head->nclasses && !k.id; i++) {
        uint16_t n = md->unit.classes[i].name;
        if (n != DGXT_NONE16 && dgxt_unit_str(&md->unit, n)->len == len && !memcmp(dgxt_ustr_bytes(dgxt_unit_str(&md->unit, n)), name, len))
            k.id = class_id(md, i);
    }
    return k;
}

dgx_tcl_ooclass_t dgx_tcl_class_at(dgx_tcl_t *tcl, const dgx_tcl_unit_t *unit, uint32_t number)
{
    dgx_tcl_ooclass_t k  = {0};
    dgxt_module_t    *md = dgxt_unit_module(tcl, unit);
    if (md && number < md->unit.head->nclasses) k.id = class_id(md, number);
    return k;
}

/* the text that names class k of u in a message: its name, or its number written in num */
static const char *class_label(const dgxt_unit_t *u, uint32_t k, char num[DGXT_NUM_TEXT_MAX])
{
    if (u->classes[k].name != DGXT_NONE16) return dgxt_ustr_bytes(dgxt_unit_str(u, u->classes[k].name));
    num[dgxt_num_int_text((int32_t)k, num)] = 0;
    return num;
}

/*
 * Whether the method proc of md may be entered from C for an object of the
 * class of id, with call naming the function: an exported method of the
 * class, as the name it has leads to; else the program is told, false.
 */
DGXT_STEP static bool class_enters(dgx_tcl_t *tcl, const char *call, uint32_t id, dgxt_module_t *md, uint32_t proc, dgxt_module_t **cmod, uint32_t *cls)
{
    char   num[DGXT_NUM_TEXT_MAX], cnum[DGXT_NUM_TEXT_MAX];
    size_t len;
    *cmod = class_of(tcl, id, cls);
    if (!*cmod) {
        REFUSE(tcl, call, " refused: no such class");
        return false;
    }
    /* the objects of a class a script makes are no owners, which C gives */
    if ((*cmod)->unit.classes[*cls].flags & DGXT_CLASS_OBJECTS) {
        REFUSE(tcl, call, " refused: the scripts make the objects of class \"", class_label(&(*cmod)->unit, *cls, cnum),
               "\", which no owner the program gives is");
        return false;
    }
    /* a module with classes is loaded only where the build keeps them, dgxt_build.classes */
    if (*cmod != md || !dgxt_build.classes->has(&md->unit, *cls, proc, true)) {
        REFUSE(tcl, call, " refused: procedure \"", dgxt_unit_proc_label(&md->unit, proc, num, &len), "\" is no method class \"",
               class_label(&(*cmod)->unit, *cls, cnum), "\" exports");
        return false;
    }
    return true;
}

/*
 * Whether procedure proc of md may be entered from C, by call, for an
 * object of class cls, an id or 0 for none, its module and number into
 * *cmod and *k; else the program is told why. A procedure with no class
 * is one that is no method; the functions with a class check it by
 * class_enters(), which a program that names no class leaves out.
 */
typedef bool (*entry_t)(dgx_tcl_t *tcl, const char *call, uint32_t cls, dgxt_module_t *md, uint32_t proc, dgxt_module_t **cmod, uint32_t *k);

/* the error of a method entered as a procedure, which with enters: false */
static __attribute__((noinline, cold)) bool method_refused(dgx_tcl_t *tcl, const char *call, const char *with, const dgxt_module_t *md, uint32_t proc)
{
    char   num[DGXT_NUM_TEXT_MAX];
    size_t len;
    REFUSE(tcl, call, " refused: procedure \"", dgxt_unit_proc_label(&md->unit, proc, num, &len), "\" is a method, which ", with,
           " enters with the class of its object");
    return false;
}

/* whether a procedure entered as one is none of the methods, else the error of method_refused() */
static inline bool no_method(dgx_tcl_t *tcl, const char *call, const char *with, const dgxt_module_t *md, uint32_t proc)
{
    return !dgxt_unit_method(&md->unit, proc) || method_refused(tcl, call, with, md, proc);
}

static bool light_entry(dgx_tcl_t *tcl, const char *call, uint32_t cls, dgxt_module_t *md, uint32_t proc, dgxt_module_t **cmod, uint32_t *k)
{
    (void)cls, *cmod = NULL, *k = 0;
    return no_method(tcl, call, "dgx_tcl_light_enter()", md, proc);
}

static bool call_entry(dgx_tcl_t *tcl, const char *call, uint32_t cls, dgxt_module_t *md, uint32_t proc, dgxt_module_t **cmod, uint32_t *k)
{
    (void)cls, *cmod = NULL, *k = 0;
    return no_method(tcl, call, "dgx_tcl_method_call()", md, proc);
}

/* ---- Records ------------------------------------------------------------ */

size_t dgx_tcl_light_size(uint32_t cells)
{
    return DGX_TCL_LIGHT_SIZE(cells);
}

dgx_tcl_status_t dgx_tcl_light_init(dgx_tcl_light_t *light, uint32_t cells)
{
    /* the cells are read as words, which an Xtensa reads only at an address divisible by 4 */
    if (cells > DGX_TCL_LIGHT_CELLS_MAX || (uintptr_t)light % 4u) return DGX_TCL_ERROR;
    *light = (dgx_tcl_light_t){.state = DGXT_LIGHT_ENDED, .cells = (uint8_t)cells};
    memset(dgxt_light_cells(light), 0, DGX_TCL_LIGHT_SIZE(cells) - sizeof *light);
    return DGX_TCL_OK;
}

/* whether procedure p of md fits the working stack of light contexts; else the call is refused with the cells it needs */
static bool room_for(dgx_tcl_t *tcl, const char *call, const dgxt_module_t *md, uint32_t p)
{
    uint32_t need = dgxt_light_room(&md->unit, p), has = tcl->config.light_cells;
    if (need <= has) return true;
    char needs[DGXT_NUM_TEXT_MAX], cells[DGXT_NUM_TEXT_MAX];
    needs[dgxt_num_int_text(need, needs)] = 0;
    cells[dgxt_num_int_text(has, cells)]  = 0;
    char   num[DGXT_NUM_TEXT_MAX];
    size_t len;
    REFUSE(tcl, call, " refused: procedure \"", dgxt_unit_proc_label(&md->unit, p, num, &len), "\" needs ", needs,
           " cells of the working stack, more than the ", cells, " light contexts have");
    return false;
}

/* whether the light context of the record runs now: a working context of a level that runs has it, whatever the record says */
static bool runs(const dgx_tcl_t *tcl, const dgx_tcl_light_t *light)
{
    const dgxt_ctx_t *x = tcl->works;
    for (uint32_t i = 0; i < tcl->lights; i++, x = x->next)
        if (x->light == light) return true;
    return false;
}

/* the light context at the start of procedure proc, for an object of class cls, the id of one or 0 for none; call names the function */
static dgx_tcl_status_t enter(dgx_tcl_t *tcl, dgx_tcl_light_t *light, uint32_t cls, dgx_tcl_proc_t proc, const char *call, entry_t may)
{
    uint32_t p, k;
    if (dgxt_refused_inside(tcl, call)) return DGX_TCL_ERROR;
    if (runs(tcl, light)) {
        REFUSE(tcl, call, " refused: the light context runs");
        return DGX_TCL_ERROR;
    }
    light->state      = DGXT_LIGHT_ENDED;
    dgxt_module_t *md = proc_of(tcl, proc.id, &p), *cmod;
    if (!md) {
        REFUSE(tcl, call, " refused: no such procedure");
        return DGX_TCL_ERROR;
    }
    if (!may(tcl, call, cls, md, p, &cmod, &k)) return DGX_TCL_ERROR;
    const dgxt_unit_t  *u        = &md->unit;
    const dgxt_block_t *b        = dgxt_unit_proc(u, p);
    const dgxt_block_t *pr       = b;
    const uint16_t     *defaults = dgxt_block_defaults(u, b);
    char                num[DGXT_NUM_TEXT_MAX];
    size_t              nlen;
    bool                args     = b->flags & DGXT_PROC_ARGS;
    if (b->nlocals > light->cells) {
        char        has[DGXT_NUM_TEXT_MAX], cells[DGXT_NUM_TEXT_MAX];
        const char *name                              = dgxt_unit_proc_label(u, p, num, &nlen);
        has[dgxt_num_int_text(b->nlocals, has)]       = 0;
        cells[dgxt_num_int_text(light->cells, cells)] = 0;
        REFUSE(tcl, call, " refused: procedure \"", name, "\" has ", has, " local variables, more than the ", cells, " cells of the light context");
        return DGX_TCL_ERROR;
    }
    if (!room_for(tcl, call, md, p)) return DGX_TCL_ERROR;
    uint32_t *cells = dgxt_light_cells(light);
    uint8_t  *kinds = dgxt_light_kinds(light);
    /* a call with no words: each parameter its default value, args the empty list, the other locals none */
    for (uint32_t i = 0; i < b->nlocals; i++) {
        kinds[i] = DGXT_LCELL_NONE;
        cells[i] = 0;
        if (i >= pr->nparams) continue;
        if (args && i + 1u == pr->nparams) {
            kinds[i] = DGXT_LCELL_EMPTY;
            continue;
        }
        if (defaults[i] == DGXT_NONE16) {
            REFUSE(tcl, call, " refused: procedure \"", dgxt_unit_proc_label(u, p, num, &nlen),
                   "\" has parameters that need words, which a light context does not give");
            return DGX_TCL_ERROR;
        }
        /* a default value is a string of the module */
        kinds[i] = DGXT_LCELL_USTR;
        cells[i] = (uint32_t)((const uint8_t *)dgxt_unit_str(u, defaults[i]) - u->base);
    }
    light->module = md->number;
    light->proc   = (uint16_t)p;
    light->pc     = 0;
    light->cls    = cls;
    light->state  = DGXT_LIGHT_START;
    return DGX_TCL_OK;
}

/* no class, an id of 0, is refused as one of no module loaded is, by class_enters() */
dgx_tcl_status_t dgx_tcl_light_enter(dgx_tcl_t *tcl, dgx_tcl_light_t *light, dgx_tcl_ooclass_t cls, dgx_tcl_proc_t method)
{
    return enter(tcl, light, cls.id, method, "dgx_tcl_light_enter()", class_enters);
}

dgx_tcl_status_t dgx_tcl_light_enter_proc(dgx_tcl_t *tcl, dgx_tcl_light_t *light, dgx_tcl_proc_t proc)
{
    return enter(tcl, light, 0, proc, "dgx_tcl_light_enter_proc()", light_entry);
}

dgx_tcl_ooclass_t dgx_tcl_light_class(const dgx_tcl_light_t *light)
{
    return (dgx_tcl_ooclass_t){light->cls};
}

/* a record that goes on: at the start of its procedure, or paused in a call, which uses the result or lets it go */
static inline bool goes_on(const dgx_tcl_light_t *light)
{
    return light->state == DGXT_LIGHT_START || light->state == DGXT_LIGHT_PAUSED || light->state == DGXT_LIGHT_PAUSED_VOID;
}

dgx_tcl_proc_t dgx_tcl_light_proc(const dgx_tcl_light_t *light)
{
    dgx_tcl_proc_t p = {0};
    if (goes_on(light)) p.id = ((uint32_t)light->module + 1u) << 16 | light->proc;
    return p;
}

static dgx_tcl_status_t refuse_record(dgx_tcl_t *tcl, const char *why)
{
    REFUSE(tcl, "dgx_tcl_light_check() refused the record: ", why);
    return DGX_TCL_ERROR;
}

dgx_tcl_status_t dgx_tcl_light_check(dgx_tcl_t *tcl, const dgx_tcl_light_t *light, uint32_t cells)
{
    uint32_t p;
    bool     place;
    if (dgxt_refused_inside(tcl, "dgx_tcl_light_check()")) return DGX_TCL_ERROR;
    if ((uintptr_t)light % 4u || light->cells != cells) return refuse_record(tcl, "its cells are not those of its storage");
    if (light->state == DGXT_LIGHT_ENDED) return DGX_TCL_OK;
    if (!goes_on(light)) return refuse_record(tcl, "it is in no state a light context has");
    dgxt_module_t *md = proc_of(tcl, ((uint32_t)light->module + 1u) << 16 | light->proc, &p), *cmod = NULL;
    uint32_t       k = 0;
    if (!md) return refuse_record(tcl, "its procedure is in no module loaded");
    /* the class of its object, of a module loaded; a method at the bottom is one of that class */
    if (light->cls && !(cmod = class_of(tcl, light->cls, &k))) return refuse_record(tcl, "its class is in no module loaded");
    if (dgxt_unit_method(&md->unit, p) && (!light->cls || cmod != md || !dgxt_build.classes->has(&md->unit, k, p, false)))
        return refuse_record(tcl, "its procedure is a method its class has not");
    const dgxt_unit_t *u  = &md->unit;
    uint32_t           nl = dgxt_unit_proc(u, p)->nlocals;
    if (nl > cells) return refuse_record(tcl, "its procedure has more local variables than it has cells");
    if (!room_for(tcl, "dgx_tcl_light_check()", md, p)) return DGX_TCL_ERROR;
    /* the record is only read */
    dgx_tcl_light_t *l     = (dgx_tcl_light_t *)light;
    const uint32_t  *cell  = dgxt_light_cells(l);
    const uint8_t   *kinds = dgxt_light_kinds(l);
    for (uint32_t i = 0; i < nl; i++)
        if (!dgxt_light_cell_good(u, kinds[i], cell[i])) return refuse_record(tcl, "a cell holds what no pause writes");
    if (light->state == DGXT_LIGHT_START)
        return light->pc ? refuse_record(tcl, "at the start of its procedure, it goes on at another place") : DGX_TCL_OK;
    if (dgxt_unit_pause_place(tcl->config.memory, u, p, light->pc, light->state == DGXT_LIGHT_PAUSED_VOID, &place) != DGXT_OK) {
        REFUSE(tcl, "out of memory");
        return DGX_TCL_ERROR;
    }
    return place ? DGX_TCL_OK : refuse_record(tcl, "it goes on at a place no pause leaves");
}

/* ---- Running ------------------------------------------------------------ */

/* the working context of level depth, made at its first need; NULL without memory */
static dgxt_ctx_t *work_new(dgx_tcl_t *tcl, uint32_t depth);

static inline __attribute__((always_inline)) dgxt_ctx_t *work_of(dgx_tcl_t *tcl, uint32_t depth)
{
    dgxt_ctx_t *x = tcl->works;
    for (uint32_t i = 0; x && i < depth; i++)
        x = x->next;
    return x ? x : work_new(tcl, depth);
}

/* the same when the level has none yet: made, last in the list */
static dgxt_ctx_t *work_new(dgx_tcl_t *tcl, uint32_t depth)
{
    dgxt_ctx_t **at = &tcl->works;
    for (uint32_t i = 0; *at && i < depth; i++)
        at = &(*at)->next;
    uint32_t    ncells = tcl->config.light_cells;
    dgxt_ctx_t *x      = dgxt_alloc(tcl->config.memory, sizeof *x + (size_t)ncells * sizeof(dgxt_value_t));
    if (!x) return NULL;
    *x = (dgxt_ctx_t){
        .tcl = tcl, .mod = (dgxt_module_t *)&dgxt_list_runner, .ncells = ncells, .state = DGXT_CTX_DONE, .origin = DGXT_ORIGIN_LIGHT, .eline = 1};
    *at = x;
    return x;
}

DGXT_HOT dgx_tcl_light_status_t dgx_tcl_light_resume(dgx_tcl_t *tcl, dgx_tcl_light_t *light, void *owner, uint32_t steps, int32_t *value)
{
    uint32_t depth = tcl->config.light_depth, proc;
    int32_t  given = 0;
    if (dgxt_refused_inside(tcl, "dgx_tcl_light_resume()")) goto refused;
    const char *why = runs(tcl, light)     ? "the light context runs already"
                    : !goes_on(light)      ? "the light context has ended"
                    : tcl->lights >= depth ? "too many light contexts and calls from C run one inside another"
                                           : NULL;
    if (why) {
        REFUSE(tcl, "dgx_tcl_light_resume() refused: ", why);
        goto refused;
    }
    dgxt_ctx_t *x = work_of(tcl, tcl->lights);
    if (!x) {
        REFUSE(tcl, "out of memory");
        goto refused;
    }
    dgxt_module_t *md = proc_of(tcl, ((uint32_t)light->module + 1u) << 16 | light->proc, &proc);
    uint32_t       k  = 0;
    x->light          = light;
    x->owner          = owner;
    x->cmod           = light->cls ? class_of(tcl, light->cls, &k) : NULL;
    x->cls            = (uint16_t)k;
    if (!md || (light->cls && !x->cmod) || !dgxt_light_begin(x, md, light->state)) {
        light->state = DGXT_LIGHT_ENDED;
        dgxt_ctx_clear(x);
        /* a procedure the working stack does not hold is told as dgx_tcl_light_enter() tells it */
        if (!md || room_for(tcl, "dgx_tcl_light_resume()", md, proc))
            REFUSE(tcl, "dgx_tcl_light_resume() refused: the light context is spoiled, or its procedure gone");
        goto refused;
    }
    x->state       = DGXT_CTX_READY;
    tcl->light_ops = &dgxt_light_ops;

    /*
     * The call that runs, and the record of first entries when it is that of
     * the command whose function resumed this one, are kept for it; the
     * commands of this one find its owner in the record. The record keeps
     * what it said until the run ends: a copy taken meanwhile is the light
     * context at its last pause. The level stays taken until the working
     * context is cleared, as the functions of commands cancelled when the
     * steps run out may resume others.
     */
    dgx_tcl_call_t *call = tcl->call, first;
    void           *was  = tcl->first.owner;
    if (call == &tcl->first) {
        first = tcl->first;
        dgxt_first_rest(tcl);
    }
    tcl->first.owner = owner;
    tcl->call        = NULL;
    tcl->lights++;
    tcl->nested += call != NULL;
    uint32_t left = steps;
    dgxt_ctx_run(x, &left);

    dgx_tcl_light_status_t status = DGX_TCL_LIGHT_PAUSED;
    if (x->state == DGXT_CTX_PAUSED) {
        /* the cells and the place are written, and the working context holds nothing of it; the form of the call it paused in */
        light->state = x->paused_void ? DGXT_LIGHT_PAUSED_VOID : DGXT_LIGHT_PAUSED;
        given        = x->value;
        dgxt_light_rest(x);
    } else {
        /* the steps ran out unless it ended: it ends with the error that says where it was */
        light->state = DGXT_LIGHT_ENDED;
        if (x->state != DGXT_CTX_DONE && dgxt_light_spent(x, steps)) status = DGX_TCL_LIGHT_SPENT;
        else if (x->code == DGX_TCL_OK) {
            dgxt_num_t num;
            if (dgxt_num_of(x->result, &num) == DGXT_NUM_INT) given = num.i;
            status = DGX_TCL_LIGHT_ENDED;
        } else status = DGX_TCL_LIGHT_FAILED;
        if (status != DGX_TCL_LIGHT_ENDED) dgxt_ctx_report(tcl, x);
        dgxt_ctx_clear(x);
    }
    tcl->nested -= call != NULL;
    tcl->lights--;
    if (call == &tcl->first) tcl->first = first;
    tcl->first.owner = was;
    tcl->call        = call;
    if (value) *value = given;
    return status;
refused:
    if (value) *value = 0;
    return DGX_TCL_LIGHT_FAILED;
}

/* ---- Procedures called from C ------------------------------------------- */

/*
 * The record every procedure called from C runs with, which only the
 * working contexts read: a pause there is the error that the procedure runs
 * to its end before anything is written (vm.c), so it may lie in flash and
 * serve every interpreter at once.
 */
static const dgx_tcl_light_t sync_light = {.state = DGXT_LIGHT_SYNC};

/*
 * procedure proc called from C, for an object of class cls, the id of one or 0 for none; call names the function.
 * Inlined into each of its two callers, so that may is called directly and a procedure with no class pays for no
 * class: a firmware links only the one it calls.
 */
static inline __attribute__((always_inline)) dgx_tcl_called_t sync_call(dgx_tcl_t *tcl, uint32_t cls, dgx_tcl_proc_t proc, void *owner,
                                                                        const dgx_tcl_number_t *words, uint32_t n, uint32_t steps,
                                                                        dgx_tcl_number_t *result, const char *call_name, entry_t may)
{
    uint32_t depth = tcl->config.light_depth, p, k = 0;
    if (result) *result = dgx_tcl_number_int(0);
    if ((tcl->notifying || tcl->telling) && dgxt_refused_inside(tcl, call_name)) return DGX_TCL_CALLED_FAILED;
    dgxt_module_t *md = proc_of(tcl, proc.id, &p), *cmod = NULL;
    const char    *why = !md ? "no such procedure" : tcl->lights >= depth ? "too many light contexts and calls from C run one inside another" : NULL;
    for (uint32_t i = 0; i < n; i++)
        if (words[i].is_float && words[i].f != words[i].f) why = "a float word is no number";
    if (!why && !may(tcl, call_name, cls, md, p, &cmod, &k)) return DGX_TCL_CALLED_FAILED;
    dgxt_ctx_t *x = why ? NULL : work_of(tcl, tcl->lights);
    if (!x) {
        if (why) REFUSE(tcl, call_name, " refused: ", why);
        else REFUSE(tcl, "out of memory");
        return DGX_TCL_CALLED_FAILED;
    }
    x->cmod        = cmod;
    x->cls         = (uint16_t)k;
    x->light       = (dgx_tcl_light_t *)(uintptr_t)&sync_light;
    x->owner       = owner;
    tcl->light_ops = &dgxt_light_ops;

    /* the call that runs is kept, as dgx_tcl_light_resume() keeps it, and so is the level until the working context is let go */
    dgx_tcl_call_t *call = tcl->call, first;
    void           *was  = tcl->first.owner;
    if (call == &tcl->first) {
        first = tcl->first;
        dgxt_first_rest(tcl);
    }
    tcl->first.owner = owner;
    tcl->call        = NULL;
    tcl->lights++;
    tcl->nested += call != NULL;
    dgxt_sync_begin(x, md, p, words, n);
    uint32_t left = steps;
    dgxt_ctx_run(x, &left);

    /* the steps ran out unless it ended, which it may have done with its last step */
    dgx_tcl_called_t status = x->state == DGXT_CTX_DONE || !dgxt_light_spent(x, steps) ? DGX_TCL_CALLED_NUMBER : DGX_TCL_CALLED_SPENT;
    if (status == DGX_TCL_CALLED_NUMBER && x->code == DGX_TCL_OK) {
        /* the number the procedure ended with, read where it lies; its value goes, and the working context holds nothing */
        dgxt_value_t v = x->result;
        dgxt_num_t   num;
        if (v.kind == DGXT_INT) num = (dgxt_num_t){DGXT_NUM_INT, {.i = v.i}};
        else if (v.kind == DGXT_FLOAT) num = (dgxt_num_t){DGXT_NUM_FLOAT, {.f = v.f}};
        else if (v.kind == DGXT_EMPTY) num.kind = DGXT_NUM_NONE;
        else dgxt_num_of(v, &num);
        if (num.kind == DGXT_NUM_INT) {
            if (result) *result = dgx_tcl_number_int(num.i);
        } else if (num.kind == DGXT_NUM_FLOAT) {
            if (result) *result = dgx_tcl_number_float(num.f);
        } else status = DGX_TCL_CALLED_DONE;
        if (DGXT_COUNTED(v.kind)) dgxt_drop(tcl->config.memory, v);
        x->result = dgxt_value_none();
        if (x->lingers) dgxt_ctx_lingering_go(x);
    } else {
        /* an error, or the steps ran out */
        if (status != DGX_TCL_CALLED_SPENT) status = DGX_TCL_CALLED_FAILED;
        dgxt_ctx_report(tcl, x);
        dgxt_ctx_clear(x);
    }
    tcl->nested -= call != NULL;
    tcl->lights--;
    if (call == &tcl->first) tcl->first = first;
    tcl->first.owner = was;
    tcl->call        = call;
    return status;
}

dgx_tcl_called_t dgx_tcl_proc_call(dgx_tcl_t *tcl, dgx_tcl_proc_t proc, void *owner, const dgx_tcl_number_t *words, uint32_t n, uint32_t steps,
                                   dgx_tcl_number_t *result)
{
    return sync_call(tcl, 0, proc, owner, words, n, steps, result, "dgx_tcl_proc_call()", call_entry);
}

DGXT_STEP dgx_tcl_called_t dgx_tcl_method_call(dgx_tcl_t *tcl, dgx_tcl_ooclass_t cls, dgx_tcl_proc_t method, void *owner, const dgx_tcl_number_t *words,
                                     uint32_t n, uint32_t steps, dgx_tcl_number_t *result)
{
    return sync_call(tcl, cls.id, method, owner, words, n, steps, result, "dgx_tcl_method_call()", class_enters);
}

/* ---- Commands ----------------------------------------------------------- */

DGXT_STEP dgx_tcl_status_t dgx_tcl_word_proc(dgx_tcl_call_t *call, const dgx_tcl_value_t *w, dgx_tcl_proc_t *proc)
{
    dgxt_value_t v;
    if (!dgxt_proc_word(call->x, *w, &proc->id, &v)) return DGX_TCL_OK;
    dgxt_drop(call->tcl->config.memory, call->out);
    call->out     = v;
    call->failure = dgxt_value_none();
    return DGX_TCL_ERROR;
}

DGXT_HOT dgx_tcl_status_t dgx_tcl_light_pause(dgx_tcl_call_t *call, int32_t value)
{
    call->tcl->light_ops = &dgxt_light_ops;
    call->ask            = DGXT_ASK_PAUSE;
    call->ms             = value;
    return DGX_TCL_OK;
}

DGXT_STEP dgx_tcl_status_t dgx_tcl_jump(dgx_tcl_call_t *call, dgx_tcl_proc_t proc)
{
    call->tcl->light_ops = &dgxt_light_ops;
    call->ask            = DGXT_ASK_JUMP;
    call->event          = proc.id;
    return DGX_TCL_OK;
}
