/*
 * Compiler plugin: pointers take 4 bytes in memory, as on the PS2 (and as with Sony's own PS3 compiler). The calls and
 * registers stay 64-bit, so the code links with the PS3 libraries, as long as no structure with a pointer in it is shared
 * with them (PSL1GHT marks its own with ATTRIBUTE_PRXPTR, which is the same thing).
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

int plugin_init(plugin_name_args *, plugin_gcc_version *)
{
    was = targetm.target_option.override;
    targetm.target_option.override = ptr32;

    /* the compiler's table of instructions is read-only */
    insn_gen_fn *f = const_cast<insn_gen_fn *>(&insn_data[CODE_FOR_movsi].genfun);
    size_t page = (size_t)f & ~4095ul;
    if (mprotect((void *)page, 8192, PROT_READ | PROT_WRITE)) return 1;
    movsi = (rtx_insn * (*)(rtx, rtx)) f->func;
    f->func = (insn_gen_fn::stored_funcptr)move;
    return 0;
}
