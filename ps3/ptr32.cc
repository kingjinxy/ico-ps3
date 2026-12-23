/*
 * Compiler plugin, two things.
 *
 * 1. Pointers take 4 bytes in memory, as on the PS2 (and as with Sony's own PS3 compiler). The calls and
 * registers stay 64-bit, so the code links with the PS3 libraries, as long as no structure with a pointer in it is shared
 * with them (PSL1GHT marks its own with ATTRIBUTE_PRXPTR, which is the same thing).
 *
 * 2. With -fplugin-arg-ptr32-lowfirst, for the game's files: 8-byte integers lie in memory with the low word first, as on
 * the PS2, each word in the PS3's own order. The game often reads two ints, floats or pointers as one 8-byte number, or the
 * other way round. Every load and store of one gets a rotation by 32 bits, and so do the constants in data.
 */
#include "gcc-plugin.h"
#include "target.h"
#include "rtl.h"
#include "tree.h"
#include "memmodel.h"
#include "emit-rtl.h"
#include "explow.h"
#include "expr.h"
#include "insn-codes.h"
#include "insn-config.h"
#include "recog.h"
#include "gimple.h"
#include "diagnostic-core.h"
#include "gimple-iterator.h"
#include "gimple-fold.h"
#include "cfghooks.h"
#include "ssa.h"
#include "tree-pass.h"
#include "context.h"
#include "cgraph.h"
#include "tree-cfg.h"
#include "fold-const.h"
#include <sys/mman.h>

int plugin_is_GPL_compatible;
static void (*was)(void);
static rtx_insn *(*movsi)(rtx, rtx);

static void ptr32(void)
{
    was();
    rs6000_pointer_size = 32;
}

/* The address of a variable: the PowerPC part only loads it as 8 bytes, so do that and keep the low half. */
static rtx_insn *move(rtx to, rtx from)
{
    if (GET_CODE(from) == SYMBOL_REF || GET_CODE(from) == LABEL_REF || GET_CODE(from) == CONST) {
        rtx r = force_reg(Pmode, convert_memory_address(Pmode, from));
        from = gen_lowpart(SImode, r);
    }
    return movsi(to, from);
}

static bool eight(tree type)
{
    return INTEGRAL_TYPE_P(type) && TYPE_PRECISION(type) == 64;
}

static bool inMemory(tree t)
{
    return eight(TREE_TYPE(t)) && !is_gimple_val(t) && !is_gimple_reg(t) && !reverse_storage_order_for_component_p(t);
}

static const pass_data lowFirstData = {GIMPLE_PASS, "lowfirst", OPTGROUP_NONE, TV_NONE, PROP_cfg | PROP_ssa, 0, 0, 0,
                                       TODO_update_ssa};

struct LowFirst : gimple_opt_pass {
    LowFirst() : gimple_opt_pass(lowFirstData, g) {}

    /* before or after `gsi`: to = from, turned around */
    static void turn(gimple_stmt_iterator *gsi, tree to, tree from, bool after)
    {
        gimple *s = gimple_build_assign(to, LROTATE_EXPR, from, build_int_cst(integer_type_node, 32));

        if (after)
            gsi_insert_after(gsi, s, GSI_NEW_STMT);
        else
            gsi_insert_before(gsi, s, GSI_SAME_STMT);
    }

    unsigned int execute(function *fun) final override
    {
        basic_block bb;

        FOR_EACH_BB_FN(bb, fun)
        {
            for (gimple_stmt_iterator gsi = gsi_start_bb(bb); !gsi_end_p(gsi); gsi_next(&gsi)) {
                gimple *s = gsi_stmt(gsi);

                if (gimple_code(s) == GIMPLE_ASM) {
                    gasm *a = as_a<gasm *>(s);
                    for (unsigned i = 0; i < gimple_asm_ninputs(a); i++)
                        if (inMemory(TREE_VALUE(gimple_asm_input_op(a, i))))
                            error_at(gimple_location(s), "8-byte number in memory given to asm");
                    for (unsigned i = 0; i < gimple_asm_noutputs(a); i++)
                        if (inMemory(TREE_VALUE(gimple_asm_output_op(a, i))))
                            error_at(gimple_location(s), "8-byte number in memory given to asm");
                }
                tree to = is_gimple_assign(s) || is_gimple_call(s) ? gimple_get_lhs(s) : NULL_TREE;
                if (!to || !eight(TREE_TYPE(to)))
                    continue;
                if (gimple_assign_single_p(s) && !gimple_clobber_p(s) && inMemory(gimple_assign_rhs1(s))) {
                    tree t = make_ssa_name(TREE_TYPE(to));

                    gcc_assert(TREE_CODE(to) == SSA_NAME);
                    gimple_assign_set_lhs(s, t);
                    update_stmt(s);
                    turn(&gsi, to, t, true);
                } else if (inMemory(to) && !gimple_clobber_p(s)) {
                    tree t = make_ssa_name(TREE_TYPE(to));

                    if (is_gimple_call(s)) { /* the call's result, stored by a new statement */
                        tree u = make_ssa_name(TREE_TYPE(to));

                        gcc_assert(!stmt_ends_bb_p(s));
                        gimple_call_set_lhs(s, u);
                        update_stmt(s);
                        turn(&gsi, t, u, true);
                        gsi_insert_after(&gsi, gimple_build_assign(to, t), GSI_NEW_STMT);
                    } else {
                        turn(&gsi, t, gimple_assign_rhs1(s), false);
                        gimple_assign_set_rhs1(s, t);
                        update_stmt(s);
                    }
                }
            }
        }
        return 0;
    }
};

/* the same as LowFirst for the numbers a variable starts with */
static tree turnData(tree t, hash_set<tree> *seen)
{
    unsigned HOST_WIDE_INT i;
    constructor_elt *e;

    if (TREE_CODE(t) == CONSTRUCTOR) {
        if (!seen->add(t) &&
            !(AGGREGATE_TYPE_P(TREE_TYPE(t)) && TREE_CODE(TREE_TYPE(t)) != ARRAY_TYPE &&
              TYPE_REVERSE_STORAGE_ORDER(TREE_TYPE(t))))
            FOR_EACH_VEC_SAFE_ELT(CONSTRUCTOR_ELTS(t), i, e)
                if (!e->index || TREE_CODE(e->index) != FIELD_DECL || !DECL_BIT_FIELD(e->index))
                    e->value = turnData(e->value, seen);
        return t;
    }
    if (!eight(TREE_TYPE(t)))
        return t;
    if (TREE_CODE(t) != INTEGER_CST)
        error("8-byte address in data");
    unsigned HOST_WIDE_INT v = TREE_INT_CST_LOW(t);
    return build_int_cst(TREE_TYPE(t), v << 32 | v >> 32);
}

static void allData(void *, void *)
{
    hash_set<tree> seen;
    varpool_node *v;

    FOR_EACH_VARIABLE(v)
        if (DECL_INITIAL(v->decl) && DECL_INITIAL(v->decl) != error_mark_node)
            DECL_INITIAL(v->decl) = turnData(DECL_INITIAL(v->decl), &seen);
}

int plugin_init(plugin_name_args *args, plugin_gcc_version *)
{
    was = targetm.target_option.override;
    targetm.target_option.override = ptr32;

    /* the compiler's table of instructions is read-only */
    insn_gen_fn *f = const_cast<insn_gen_fn *>(&insn_data[CODE_FOR_movsi].genfun);
    size_t page = (size_t)f & ~4095ul;
    if (mprotect((void *)page, 8192, PROT_READ | PROT_WRITE)) return 1;
    movsi = (rtx_insn * (*)(rtx, rtx)) f->func;
    f->func = (insn_gen_fn::stored_funcptr)move;

    for (int i = 0; i < args->argc; i++) {
        if (!strcmp(args->argv[i].key, "lowfirst")) {
            register_pass_info after = {new LowFirst, "ssa", 1, PASS_POS_INSERT_AFTER};

            register_callback(args->base_name, PLUGIN_PASS_MANAGER_SETUP, NULL, &after);
            register_callback(args->base_name, PLUGIN_ALL_IPA_PASSES_START, allData, NULL);
        }
    }
    return 0;
}
